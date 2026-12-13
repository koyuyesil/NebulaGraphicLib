#include "GpuGravity.h"

#include "../Graphics/Renderer/Renderer.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace Nebula
{
    namespace
    {
        // Çift duyarlıklı değerler buffer'larda uint çiftleri olarak taşınır (HLSL asdouble/asuint,
        // GLSL packDouble2x32/unpackDouble2x32): bit düzeni korunur, iki API'de de aynı yerleşim.
        // Body (32 bayt): a = (x, y), b = (z, gm).  State (80 bayt): x0 x1 | x2 v0 | v1 v2 | a0 a1 | a2 -.

        const char* HlslCommon = R"hlsl(
cbuffer SimData : register(b0) { float4 d[16]; };
struct Body  { uint4 a; uint4 b; };
struct State { uint4 p0; uint4 p1; uint4 p2; uint4 p3; uint4 p4; };

double D(uint2 v) { return asdouble(v.x, v.y); }
uint2 B(double x) { uint lo, hi; asuint(x, lo, hi); return uint2(lo, hi); }
uint U(float f) { return asuint(f); }

// 1/sqrt(x): float tahmini + 3 Newton–Raphson yinelemesi (Muller ve ark. 2010, §5.3).
double RsqrtD(double x)
{
    double y = (double)rsqrt((float)x);
    [unroll] for (int k = 0; k < 3; ++k) y = y * (1.5 - 0.5 * x * y * y);
    return y;
}

// CPU ile aynı sıra: r² = (dx² + dy²) + dz², s = GM / r³, a += s d.
void AddTerm(Body src, double3 x, inout double3 a)
{
    const double3 dd = double3(D(src.a.xy), D(src.a.zw), D(src.b.xy)) - x;
    const double r2 = dd.x * dd.x + dd.y * dd.y + dd.z * dd.z;
    if (r2 > 0.0)
    {
        const double y = RsqrtD(r2);
        const double s = D(src.b.zw) * (y * y * y);
        a += s * dd;
    }
}
)hlsl";

        const char* HlslAccel = R"hlsl(
StructuredBuffer<Body>   Bodies : register(t0);
RWStructuredBuffer<Body> Acc    : register(u0);

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    const uint n = U(d[0].x);
    const uint i = id.x;
    if (i >= n) return;
    const Body self = Bodies[i];
    const double3 x = double3(D(self.a.xy), D(self.a.zw), D(self.b.xy));
    double3 a = double3(0.0, 0.0, 0.0);
    for (uint j = 0; j < n; ++j)
        if (j != i) AddTerm(Bodies[j], x, a);
    Body o;
    o.a = uint4(B(a.x), B(a.y));
    o.b = uint4(B(a.z), 0, 0);
    Acc[i] = o;
}
)hlsl";

        const char* HlslPropagate = R"hlsl(
StructuredBuffer<Body>    Table   : register(t0);   // (adım + 1) × K
RWStructuredBuffer<State> States  : register(u0);   // araç başına x, v, a
RWStructuredBuffer<Body>  Samples : register(u1);   // araç başına parça örnekleri

double3 Field(uint row, uint k, double3 x)
{
    double3 a = double3(0.0, 0.0, 0.0);
    for (uint j = 0; j < k; ++j) AddTerm(Table[row * k + j], x, a);
    return a;
}

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    const uint m = U(d[0].x), k = U(d[0].y), steps = U(d[0].z), flags = U(d[0].w);
    const double h = D(uint2(U(d[1].x), U(d[1].y))), hh = D(uint2(U(d[1].z), U(d[1].w)));
    const double h2 = D(uint2(U(d[2].x), U(d[2].y)));
    const uint sampleEvery = U(d[2].z), sampleStride = U(d[2].w);
    const uint i = id.x;
    if (i >= m) return;

    State st = States[i];
    double3 x = double3(D(st.p0.xy), D(st.p0.zw), D(st.p1.xy));
    double3 v = double3(D(st.p1.zw), D(st.p2.xy), D(st.p2.zw));
    double3 a = double3(D(st.p3.xy), D(st.p3.zw), D(st.p4.xy));
    if (flags & 1u) a = Field(0, k, x);

    for (uint s = 0; s < steps; ++s)
    {
        x = x + v * h + a * hh;
        const double3 a1 = Field(s + 1, k, x);
        v = v + (a + a1) * h2;
        a = a1;
        if ((flags & 2u) && (s + 1) % sampleEvery == 0)
        {
            Body o;
            o.a = uint4(B(x.x), B(x.y));
            o.b = uint4(B(x.z), 0, 0);
            Samples[i * sampleStride + (s + 1) / sampleEvery - 1] = o;
        }
    }
    st.p0 = uint4(B(x.x), B(x.y));
    st.p1 = uint4(B(x.z), B(v.x));
    st.p2 = uint4(B(v.y), B(v.z));
    st.p3 = uint4(B(a.x), B(a.y));
    st.p4 = uint4(B(a.z), 0, 0);
    States[i] = st;
}
)hlsl";

        const char* GlslCommon = R"glsl(#version 430 core
layout(local_size_x = 64) in;
uniform vec4 u_Data[16];
struct Body  { uvec4 a; uvec4 b; };
struct State { uvec4 p0; uvec4 p1; uvec4 p2; uvec4 p3; uvec4 p4; };

double D(uvec2 v) { return packDouble2x32(v); }
uvec2 B(double x) { return unpackDouble2x32(x); }
uint U(float f) { return floatBitsToUint(f); }

// 1/sqrt(x): float tahmini + 3 Newton–Raphson yinelemesi (Muller ve ark. 2010, §5.3); HLSL ile aynı.
double RsqrtD(double x)
{
    double y = double(inversesqrt(float(x)));
    for (int k = 0; k < 3; ++k) y = y * (1.5lf - 0.5lf * x * y * y);
    return y;
}

void AddTerm(Body src, dvec3 x, inout dvec3 a)
{
    dvec3 dd = dvec3(D(src.a.xy), D(src.a.zw), D(src.b.xy)) - x;
    double r2 = dd.x * dd.x + dd.y * dd.y + dd.z * dd.z;
    if (r2 > 0.0lf)
    {
        double y = RsqrtD(r2);
        double s = D(src.b.zw) * (y * y * y);
        a += s * dd;
    }
}
)glsl";

        const char* GlslAccel = R"glsl(
layout(std430, binding = 0) readonly  buffer BodyBuf { Body Bodies[]; };
layout(std430, binding = 4) writeonly buffer AccBuf  { Body Acc[]; };

void main()
{
    uint n = U(u_Data[0].x);
    uint i = gl_GlobalInvocationID.x;
    if (i >= n) return;
    Body self = Bodies[i];
    dvec3 x = dvec3(D(self.a.xy), D(self.a.zw), D(self.b.xy));
    dvec3 a = dvec3(0.0lf);
    for (uint j = 0u; j < n; ++j)
        if (j != i) AddTerm(Bodies[j], x, a);
    Body o;
    o.a = uvec4(B(a.x), B(a.y));
    o.b = uvec4(B(a.z), 0u, 0u);
    Acc[i] = o;
}
)glsl";

        const char* GlslPropagate = R"glsl(
layout(std430, binding = 0) readonly buffer TableBuf  { Body Table[]; };
layout(std430, binding = 4)          buffer StateBuf  { State States[]; };
layout(std430, binding = 5) writeonly buffer SampleBuf { Body Samples[]; };

dvec3 Field(uint row, uint k, dvec3 x)
{
    dvec3 a = dvec3(0.0lf);
    for (uint j = 0u; j < k; ++j) AddTerm(Table[row * k + j], x, a);
    return a;
}

void main()
{
    uint m = U(u_Data[0].x), k = U(u_Data[0].y), steps = U(u_Data[0].z), flags = U(u_Data[0].w);
    double h = D(uvec2(U(u_Data[1].x), U(u_Data[1].y))), hh = D(uvec2(U(u_Data[1].z), U(u_Data[1].w)));
    double h2 = D(uvec2(U(u_Data[2].x), U(u_Data[2].y)));
    uint sampleEvery = U(u_Data[2].z), sampleStride = U(u_Data[2].w);
    uint i = gl_GlobalInvocationID.x;
    if (i >= m) return;

    State st = States[i];
    dvec3 x = dvec3(D(st.p0.xy), D(st.p0.zw), D(st.p1.xy));
    dvec3 v = dvec3(D(st.p1.zw), D(st.p2.xy), D(st.p2.zw));
    dvec3 a = dvec3(D(st.p3.xy), D(st.p3.zw), D(st.p4.xy));
    if ((flags & 1u) != 0u) a = Field(0u, k, x);

    for (uint s = 0u; s < steps; ++s)
    {
        x = x + v * h + a * hh;
        dvec3 a1 = Field(s + 1u, k, x);
        v = v + (a + a1) * h2;
        a = a1;
        if ((flags & 2u) != 0u && (s + 1u) % sampleEvery == 0u)
        {
            Body o;
            o.a = uvec4(B(x.x), B(x.y));
            o.b = uvec4(B(x.z), 0u, 0u);
            Samples[i * sampleStride + (s + 1u) / sampleEvery - 1u] = o;
        }
    }
    st.p0 = uvec4(B(x.x), B(x.y));
    st.p1 = uvec4(B(x.z), B(v.x));
    st.p2 = uvec4(B(v.y), B(v.z));
    st.p3 = uvec4(B(a.x), B(a.y));
    st.p4 = uvec4(B(a.z), 0u, 0u);
    States[i] = st;
}
)glsl";

        constexpr uint32_t BodyBytes = 32, StateBytes = 80, Group = 64;

        std::shared_ptr<ComputeShader> MakeShader(Renderer& renderer, const char* hlslBody, const char* glslBody, const char* name)
        {
            ComputeShaderDescription d;
            d.language = renderer.GetBackendType() == BackendType::DirectX11 ? ShaderLanguage::HLSL : ShaderLanguage::GLSL;
            d.source = d.language == ShaderLanguage::HLSL ? std::string(HlslCommon) + hlslBody : std::string(GlslCommon) + glslBody;
            d.debugName = name;
            return renderer.CreateComputeShader(d);
        }

        std::shared_ptr<GpuBuffer> MakeBuffer(Renderer& renderer, uint32_t elementSize, size_t count, const char* name)
        {
            GpuBufferDescription d;
            d.elementSize = elementSize;
            d.elementCount = static_cast<uint32_t>(std::max<size_t>(count, 1));
            d.unorderedAccess = true;
            d.debugName = name;
            return renderer.CreateGpuBuffer(d);
        }

        void PutUint(DrawConstants& c, size_t slot, uint32_t value) { std::memcpy(&c.data[slot], &value, sizeof(value)); }
        void PutDouble(DrawConstants& c, size_t slot, double value) { std::memcpy(&c.data[slot], &value, sizeof(value)); }

        void PackBodies(const PointMass* bodies, size_t n, std::vector<double>& out)
        {
            out.resize(4 * n);
            for (size_t i = 0; i < n; ++i)
            {
                out[4 * i + 0] = bodies[i].x[0];
                out[4 * i + 1] = bodies[i].x[1];
                out[4 * i + 2] = bodies[i].x[2];
                out[4 * i + 3] = bodies[i].gm;
            }
        }
    }

    bool GpuGravity::IsSupported(const Renderer& renderer)
    {
        return renderer.SupportsDoublePrecisionCompute();
    }

    GpuGravity::GpuGravity(Renderer& renderer)
        : m_renderer(renderer)
    {
        if (!IsSupported(renderer)) throw std::runtime_error("GpuGravity: cihaz çift duyarlıklı compute desteklemiyor.");
        m_shader = MakeShader(renderer, HlslAccel, GlslAccel, "GpuGravityAccel");
    }

    void GpuGravity::Reserve(size_t n)
    {
        if (n <= m_capacity && m_bodies) return;
        m_capacity = std::max<size_t>(n, 16);
        m_bodies = MakeBuffer(m_renderer, BodyBytes, m_capacity, "GpuGravityBodies");
        m_acc = MakeBuffer(m_renderer, BodyBytes, m_capacity, "GpuGravityAcc");
    }

    void GpuGravity::Accelerations(const PointMass* bodies, size_t n, double* acc)
    {
        if (n == 0) return;
        Reserve(n);
        PackBodies(bodies, n, m_scratch);
        m_renderer.WriteGpuBuffer(m_bodies, 0, static_cast<uint32_t>(n), m_scratch.data());

        ComputeDispatch dispatch;
        dispatch.shader = m_shader;
        dispatch.readBuffers[0] = m_bodies;
        dispatch.writeBuffers[0] = m_acc;
        PutUint(dispatch.constants, 0, static_cast<uint32_t>(n));
        dispatch.groupsX = static_cast<uint32_t>((n + Group - 1) / Group);
        m_renderer.Dispatch(dispatch);

        m_renderer.ReadGpuBuffer(m_acc, 0, static_cast<uint32_t>(n), m_scratch.data());
        for (size_t i = 0; i < n; ++i)
            for (int c = 0; c < 3; ++c) acc[3 * i + c] = m_scratch[4 * i + c];
    }

    GpuBatchPropagator::GpuBatchPropagator(Renderer& renderer)
        : m_renderer(renderer)
    {
        if (!GpuGravity::IsSupported(renderer)) throw std::runtime_error("GpuBatchPropagator: cihaz çift duyarlıklı compute desteklemiyor.");
        m_shader = MakeShader(renderer, HlslPropagate, GlslPropagate, "GpuGravityPropagate");
    }

    void GpuBatchPropagator::Propagate(const BatchPropagation& r, double* probes, size_t probeCount, double* samples)
    {
        if (probeCount == 0 || r.steps == 0) return;
        if (!r.massiveTable && r.massiveCount > 0) throw std::invalid_argument("Propagate: kütleli cisim tablosu yok.");
        const size_t k = r.massiveCount;
        const bool sampling = samples && r.sampleEvery > 0;
        // Parça uzunluğu örnek aralığının katıdır: her parça bir örnek sınırında başlar.
        const uint32_t chunk = sampling ? r.sampleEvery * std::max<uint32_t>(1, ChunkSteps / r.sampleEvery) : ChunkSteps;
        const uint32_t samplesPerChunk = sampling ? chunk / r.sampleEvery : 0;
        const uint32_t totalSamples = sampling ? r.steps / r.sampleEvery : 0;

        auto table = MakeBuffer(m_renderer, BodyBytes, static_cast<size_t>(chunk + 1) * std::max<size_t>(k, 1), "PropagateTable");
        auto states = MakeBuffer(m_renderer, StateBytes, probeCount, "PropagateStates");
        auto sampleBuffer = MakeBuffer(m_renderer, BodyBytes, probeCount * std::max<uint32_t>(samplesPerChunk, 1), "PropagateSamples");

        std::vector<double> scratch(10 * probeCount, 0.0);
        for (size_t i = 0; i < probeCount; ++i)
            for (int c = 0; c < 6; ++c) scratch[10 * i + c] = probes[6 * i + c];
        m_renderer.WriteGpuBuffer(states, 0, static_cast<uint32_t>(probeCount), scratch.data());

        std::vector<double> rows, chunkSamples;
        const double h = r.step, hh = 0.5 * h * h, h2 = 0.5 * h;
        for (uint32_t start = 0; start < r.steps; start += chunk)
        {
            const uint32_t count = std::min(chunk, r.steps - start);
            if (k > 0)
            {
                PackBodies(r.massiveTable + static_cast<size_t>(start) * k, static_cast<size_t>(count + 1) * k, rows);
                m_renderer.WriteGpuBuffer(table, 0, static_cast<uint32_t>((count + 1) * k), rows.data());
            }

            ComputeDispatch dispatch;
            dispatch.shader = m_shader;
            dispatch.readBuffers[0] = table;
            dispatch.writeBuffers[0] = states;
            dispatch.writeBuffers[1] = sampleBuffer;
            PutUint(dispatch.constants, 0, static_cast<uint32_t>(probeCount));
            PutUint(dispatch.constants, 1, static_cast<uint32_t>(k));
            PutUint(dispatch.constants, 2, count);
            PutUint(dispatch.constants, 3, (start == 0 ? 1u : 0u) | (sampling ? 2u : 0u));
            PutDouble(dispatch.constants, 4, h);
            PutDouble(dispatch.constants, 6, hh);
            PutDouble(dispatch.constants, 8, h2);
            PutUint(dispatch.constants, 10, sampling ? r.sampleEvery : 1u);
            PutUint(dispatch.constants, 11, std::max<uint32_t>(samplesPerChunk, 1));
            dispatch.groupsX = static_cast<uint32_t>((probeCount + Group - 1) / Group);
            m_renderer.Dispatch(dispatch);

            if (sampling)
            {
                const uint32_t first = start / r.sampleEvery;
                const uint32_t produced = std::min(count / r.sampleEvery, totalSamples - first);
                if (produced > 0)
                {
                    chunkSamples.resize(4 * probeCount * samplesPerChunk);
                    m_renderer.ReadGpuBuffer(sampleBuffer, 0, static_cast<uint32_t>(probeCount * samplesPerChunk), chunkSamples.data());
                    for (size_t i = 0; i < probeCount; ++i)
                        for (uint32_t q = 0; q < produced; ++q)
                            for (int c = 0; c < 3; ++c)
                                samples[(i * totalSamples + first + q) * 3 + c] = chunkSamples[(i * samplesPerChunk + q) * 4 + c];
                }
            }
        }

        m_renderer.ReadGpuBuffer(states, 0, static_cast<uint32_t>(probeCount), scratch.data());
        for (size_t i = 0; i < probeCount; ++i)
            for (int c = 0; c < 6; ++c) probes[6 * i + c] = scratch[10 * i + c];
    }
}

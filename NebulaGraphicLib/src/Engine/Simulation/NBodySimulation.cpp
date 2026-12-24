#include "NBodySimulation.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

namespace Nebula
{
    namespace
    {
        constexpr float Pi = 3.14159265358979f;

        // Buffer bağlama düzeni (DrawCommand.h): okunan t0..t3 / binding 0..3, yazılan u0..u3 / binding 4..7.
        // Sabitler (vec4 indeksleri):
        //   kuvvet/drift 0: x = dt, y = ε^2, z = G, w = N      1: x = ikinci yarım kick çarpanı (0: yalnızca ivme hesapla)
        //   yutma/birleşme 0: x = yarıçap, y = ε^2, z = G, w = N   1: x, y = kara delik indisleri
        //   çizim  0-3: görüş-izdüşüm matrisi             4: x = yıldız yarıçapı (px), y = parlaklık, zw = viewport
        //          5: rgb = renk A (doğrusal), w = renk modu  6: rgb = renk B (doğrusal), w = hız ölçeği
        //          7: y = işaretçi yarıçapı (px)   8: rgb = işaretçi rengi
        //          9: x = geçiş (0: yıldızlar, 1: kara delik işaretçileri), y, z = kara delik indisleri
        // Etiket bitleri (hız.w): 1 = ikinci galaksi, 2 = kara delik, 4 = bulge, 8 = yutulmuş

        const char* HlslForce = R"hlsl(
cbuffer SimData : register(b0) { float4 d[16]; };
StructuredBuffer<float4>   Pos : register(t0);
RWStructuredBuffer<float4> Vel : register(u0);
RWStructuredBuffer<float4> Acc : register(u1);

groupshared float4 tile[256];

// GPU Gems 3, bölüm 31: her iş grubu konumları 256'lık karolar halinde paylaşımlı belleğe alır,
// her iş parçacığı kendi cismine tüm karonun katkısını toplar.
[numthreads(256, 1, 1)]
void CSMain(uint3 gid : SV_DispatchThreadID, uint3 lid : SV_GroupThreadID)
{
    const uint  i    = gid.x;
    const uint  n    = (uint)(d[0].w + 0.5f);
    const float eps2 = d[0].y;
    const float4 pi  = Pos[i];
    float3 a = 0;

    for (uint t = 0; t < n; t += 256)
    {
        tile[lid.x] = Pos[t + lid.x];
        GroupMemoryBarrierWithGroupSync();
        [loop]  // not: [unroll(n)] HLSL'de "en fazla n yineleme" demektir, açma katsayısı değil
        for (uint j = 0; j < 256; ++j)
        {
            const float4 pj = tile[j];
            const float3 r  = pj.xyz - pi.xyz;
            const float  invR = rsqrt(dot(r, r) + eps2);  // Plummer yumuşatması; i == j katkısı r = 0 ile sıfırdır
            a += (pj.w * invR * invR * invR) * r;
        }
        GroupMemoryBarrierWithGroupSync();
    }

    a *= d[0].z;
    Acc[i] = float4(a, 0);
    float4 v = Vel[i];
    v.xyz += a * (0.5f * d[0].x * d[1].x);  // KDK: ikinci yarım kick
    Vel[i] = v;
}
)hlsl";

        const char* HlslDrift = R"hlsl(
cbuffer SimData : register(b0) { float4 d[16]; };
StructuredBuffer<float4>   Acc : register(t0);
RWStructuredBuffer<float4> Pos : register(u0);
RWStructuredBuffer<float4> Vel : register(u1);

[numthreads(256, 1, 1)]
void CSMain(uint3 gid : SV_DispatchThreadID)
{
    const uint i = gid.x;
    const float dt = d[0].x;
    float4 v = Vel[i];
    v.xyz += Acc[i].xyz * (0.5f * dt);  // KDK: ilk yarım kick
    float4 p = Pos[i];
    p.xyz += v.xyz * dt;                // drift
    Pos[i] = p;
    Vel[i] = v;
}
)hlsl";

        const char* GlslForce = R"glsl(#version 430 core
layout(local_size_x = 256) in;
layout(std430, binding = 0) readonly  buffer PosBuf { vec4 Pos[]; };
layout(std430, binding = 4)           buffer VelBuf { vec4 Vel[]; };
layout(std430, binding = 5) writeonly buffer AccBuf { vec4 Acc[]; };
uniform vec4 u_Data[16];

shared vec4 tile[256];

// GPU Gems 3, bölüm 31: karolu doğrudan toplama.
void main()
{
    uint  i    = gl_GlobalInvocationID.x;
    uint  lid  = gl_LocalInvocationID.x;
    uint  n    = uint(u_Data[0].w + 0.5);
    float eps2 = u_Data[0].y;
    vec4  pi   = Pos[i];
    vec3  a    = vec3(0.0);

    for (uint t = 0u; t < n; t += 256u)
    {
        tile[lid] = Pos[t + lid];
        memoryBarrierShared();
        barrier();
        for (uint j = 0u; j < 256u; ++j)
        {
            vec4  pj   = tile[j];
            vec3  r    = pj.xyz - pi.xyz;
            float invR = inversesqrt(dot(r, r) + eps2);  // Plummer yumuşatması
            a += (pj.w * invR * invR * invR) * r;
        }
        memoryBarrierShared();
        barrier();
    }

    a *= u_Data[0].z;
    Acc[i] = vec4(a, 0.0);
    Vel[i].xyz += a * (0.5 * u_Data[0].x * u_Data[1].x);  // KDK: ikinci yarım kick
}
)glsl";

        const char* GlslDrift = R"glsl(#version 430 core
layout(local_size_x = 256) in;
layout(std430, binding = 0) readonly buffer AccBuf { vec4 Acc[]; };
layout(std430, binding = 4)          buffer PosBuf { vec4 Pos[]; };
layout(std430, binding = 5)          buffer VelBuf { vec4 Vel[]; };
uniform vec4 u_Data[16];

void main()
{
    uint  i  = gl_GlobalInvocationID.x;
    float dt = u_Data[0].x;
    vec4 v = Vel[i];
    v.xyz += Acc[i].xyz * (0.5 * dt);  // KDK: ilk yarım kick
    Pos[i].xyz += v.xyz * dt;          // drift
    Vel[i] = v;
}
)glsl";

        // Yutak parçacığı (Bate, Bonnell & Price 1995, §2.2): her iş grubu bir kara delik için tüm parçacıkları tarar.
        // Bir yıldız yutulur ancak (i) yutma yarıçapı içindeyse, (ii) kara deliğe bağlıysa, (iii) özgül açısal momentumu
        // yutma yarıçapındaki dairesel yörüngeninkinden küçükse ve (iv) diğer kara deliğe değil bu kara deliğe daha sıkı bağlıysa.
        const char* HlslAccrete = R"hlsl(
cbuffer SimData : register(b0) { float4 d[16]; };
RWStructuredBuffer<float4> Pos : register(u0);
RWStructuredBuffer<float4> Vel : register(u1);

groupshared float4 sumMomentum[256];  // xyz = Σ m v, w = Σ m
groupshared float3 sumMoment[256];    // Σ m x

[numthreads(256, 1, 1)]
void CSMain(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID)
{
    const uint n     = (uint)(d[0].w + 0.5f);
    const uint self  = (uint)((gid.x == 0 ? d[1].x : d[1].y) + 0.5f);
    const uint other = (uint)((gid.x == 0 ? d[1].y : d[1].x) + 0.5f);
    const float racc2 = d[0].x * d[0].x;
    const float eps2  = d[0].y;
    const float G     = d[0].z;
    const float4 bp = Pos[self];
    const float4 bv = Vel[self];
    const float4 op = Pos[other];
    const float4 ov = Vel[other];

    float4 mom = float4(0, 0, 0, 0);
    float3 mx = float3(0, 0, 0);
    if (bp.w > 0.0f)
    {
        for (uint i = lid.x; i < n; i += 256)
        {
            if (i == self || i == other) continue;
            const float4 p = Pos[i];
            if (p.w <= 0.0f) continue;
            const float3 dr = p.xyz - bp.xyz;
            const float r2 = dot(dr, dr);
            if (r2 > racc2) continue;                                          // (i) yutma yarıçapı içinde
            const float4 v = Vel[i];
            const float3 dv = v.xyz - bv.xyz;
            const float e = 0.5f * dot(dv, dv) - G * bp.w * rsqrt(r2 + eps2);
            if (e >= 0.0f) continue;                                            // (ii) kara deliğe bağlı
            const float3 j = cross(dr, dv);
            if (dot(j, j) >= G * bp.w * d[0].x) continue;                      // (iii) |j| < sqrt(G M r_acc)
            if (op.w > 0.0f)
            {
                const float3 dq = p.xyz - op.xyz;
                const float3 dw = v.xyz - ov.xyz;
                if (0.5f * dot(dw, dw) - G * op.w * rsqrt(dot(dq, dq) + eps2) < e) continue; // (iv) diğerine daha sıkı bağlı
            }
            mom += float4(p.w * v.xyz, p.w);
            mx += p.w * p.xyz;
            Pos[i] = float4(p.xyz, 0.0f);
            Vel[i] = float4(v.xyz, (float)((uint)(v.w + 0.5f) | 8u));
        }
    }
    sumMomentum[lid.x] = mom;
    sumMoment[lid.x] = mx;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride = 128; stride > 0; stride >>= 1)   // paylaşımlı bellekte ağaç indirgeme
    {
        if (lid.x < stride)
        {
            sumMomentum[lid.x] += sumMomentum[lid.x + stride];
            sumMoment[lid.x] += sumMoment[lid.x + stride];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (lid.x == 0 && sumMomentum[0].w > 0.0f)
    {
        const float m = bp.w + sumMomentum[0].w;
        Pos[self] = float4((bp.w * bp.xyz + sumMoment[0]) / m, m);           // kütle merkezi
        Vel[self] = float4((bp.w * bv.xyz + sumMomentum[0].xyz) / m, bv.w);  // momentum korunumu
    }
}
)hlsl";

        const char* HlslMerge = R"hlsl(
cbuffer SimData : register(b0) { float4 d[16]; };
RWStructuredBuffer<float4> Pos : register(u0);
RWStructuredBuffer<float4> Vel : register(u1);

[numthreads(1, 1, 1)]
void CSMain()
{
    const uint i0 = (uint)(d[1].x + 0.5f);
    const uint i1 = (uint)(d[1].y + 0.5f);
    const float4 p0 = Pos[i0], p1 = Pos[i1], v0 = Vel[i0], v1 = Vel[i1];
    if (p0.w <= 0.0f || p1.w <= 0.0f) return;
    const float3 dr = p1.xyz - p0.xyz;
    const float r2 = dot(dr, dr);
    if (r2 > d[0].x * d[0].x) return;
    const float3 dv = v1.xyz - v0.xyz;
    const float M = p0.w + p1.w;
    if (0.5f * dot(dv, dv) >= d[0].z * M * rsqrt(r2 + d[0].y)) return;   // birbirine bağlı değil
    Pos[i0] = float4((p0.w * p0.xyz + p1.w * p1.xyz) / M, M);
    Vel[i0] = float4((p0.w * v0.xyz + p1.w * v1.xyz) / M, v0.w);
    Pos[i1] = float4(p1.xyz, 0.0f);
    Vel[i1] = float4(v1.xyz, (float)((uint)(v1.w + 0.5f) | 8u));
}
)hlsl";

        const char* GlslAccrete = R"glsl(#version 430 core
layout(local_size_x = 256) in;
layout(std430, binding = 4) buffer PosBuf { vec4 Pos[]; };
layout(std430, binding = 5) buffer VelBuf { vec4 Vel[]; };
uniform vec4 u_Data[16];

shared vec4 sumMomentum[256];
shared vec3 sumMoment[256];

// Yutak parçacığı (Bate, Bonnell & Price 1995): her iş grubu bir kara delik için tüm parçacıkları tarar.
void main()
{
    uint  n     = uint(u_Data[0].w + 0.5);
    uint  lid   = gl_LocalInvocationID.x;
    uint  self  = uint((gl_WorkGroupID.x == 0u ? u_Data[1].x : u_Data[1].y) + 0.5);
    uint  other = uint((gl_WorkGroupID.x == 0u ? u_Data[1].y : u_Data[1].x) + 0.5);
    float racc2 = u_Data[0].x * u_Data[0].x;
    float eps2  = u_Data[0].y;
    float G     = u_Data[0].z;
    vec4 bp = Pos[self];
    vec4 bv = Vel[self];
    vec4 op = Pos[other];
    vec4 ov = Vel[other];

    vec4 mom = vec4(0.0);
    vec3 mx = vec3(0.0);
    if (bp.w > 0.0)
    {
        for (uint i = lid; i < n; i += 256u)
        {
            if (i == self || i == other) continue;
            vec4 p = Pos[i];
            if (p.w <= 0.0) continue;
            vec3 dr = p.xyz - bp.xyz;
            float r2 = dot(dr, dr);
            if (r2 > racc2) continue;                                          // (i)
            vec4 v = Vel[i];
            vec3 dv = v.xyz - bv.xyz;
            float e = 0.5 * dot(dv, dv) - G * bp.w * inversesqrt(r2 + eps2);
            if (e >= 0.0) continue;                                             // (ii)
            vec3 j = cross(dr, dv);
            if (dot(j, j) >= G * bp.w * u_Data[0].x) continue;                 // (iii)
            if (op.w > 0.0)
            {
                vec3 dq = p.xyz - op.xyz;
                vec3 dw = v.xyz - ov.xyz;
                if (0.5 * dot(dw, dw) - G * op.w * inversesqrt(dot(dq, dq) + eps2) < e) continue; // (iv)
            }
            mom += vec4(p.w * v.xyz, p.w);
            mx += p.w * p.xyz;
            Pos[i] = vec4(p.xyz, 0.0);
            Vel[i] = vec4(v.xyz, float(uint(v.w + 0.5) | 8u));
        }
    }
    sumMomentum[lid] = mom;
    sumMoment[lid] = mx;
    memoryBarrierShared();
    barrier();
    for (uint stride = 128u; stride > 0u; stride >>= 1u)
    {
        if (lid < stride)
        {
            sumMomentum[lid] += sumMomentum[lid + stride];
            sumMoment[lid] += sumMoment[lid + stride];
        }
        memoryBarrierShared();
        barrier();
    }
    if (lid == 0u && sumMomentum[0].w > 0.0)
    {
        float m = bp.w + sumMomentum[0].w;
        Pos[self] = vec4((bp.w * bp.xyz + sumMoment[0]) / m, m);
        Vel[self] = vec4((bp.w * bv.xyz + sumMomentum[0].xyz) / m, bv.w);
    }
}
)glsl";

        const char* GlslMerge = R"glsl(#version 430 core
layout(local_size_x = 1) in;
layout(std430, binding = 4) buffer PosBuf { vec4 Pos[]; };
layout(std430, binding = 5) buffer VelBuf { vec4 Vel[]; };
uniform vec4 u_Data[16];

void main()
{
    uint i0 = uint(u_Data[1].x + 0.5);
    uint i1 = uint(u_Data[1].y + 0.5);
    vec4 p0 = Pos[i0], p1 = Pos[i1], v0 = Vel[i0], v1 = Vel[i1];
    if (p0.w <= 0.0 || p1.w <= 0.0) return;
    vec3 dr = p1.xyz - p0.xyz;
    float r2 = dot(dr, dr);
    if (r2 > u_Data[0].x * u_Data[0].x) return;
    vec3 dv = v1.xyz - v0.xyz;
    float M = p0.w + p1.w;
    if (0.5 * dot(dv, dv) >= u_Data[0].z * M * inversesqrt(r2 + u_Data[0].y)) return;
    Pos[i0] = vec4((p0.w * p0.xyz + p1.w * p1.xyz) / M, M);
    Vel[i0] = vec4((p0.w * v0.xyz + p1.w * v1.xyz) / M, v0.w);
    Pos[i1] = vec4(p1.xyz, 0.0);
    Vel[i1] = vec4(v1.xyz, float(uint(v1.w + 0.5) | 8u));
}
)glsl";

        // Görelilik kayıp konisi (Schwarzschild): v << c (E ~ 1) ile yaklaşan bir cisim olay ufkuna ancak kara deliğe göre
        // özgül açısal momentumu J < 4GM/c ise düşer (Shapiro & Teukolsky 1983, §12.4; MTW 1973, §25.5).
        // Leapfrog'un drift aşamasında her cisim yarım adım hızıyla doğru boyunca ilerler; bağıl yörünge bu adımda en yakın
        // noktasından geçtiyse (r·u işaret değiştirdi) ve bu nokta yumuşatma bölgesindeyse (r_min < ε: orada yörünge
        // çözülemez), yakalama koşulu küresel potansiyelde korunan J ile sınanır. r_min > ε ise yörünge çözülmüştür ve
        // en yakın geçiş 4GM/c^2 ölçeğinin milyonlarca katıdır: yakalama yoktur. Kütle, momentum ve kütle merkezi korunur.
        // Sabitler: d[0] = (dt, ε², G, N), d[1] = (kara delik 0, kara delik 1, 4G/c, -).
        const char* HlslLossCone = R"hlsl(
cbuffer SimData : register(b0) { float4 d[16]; };
StructuredBuffer<float4>   Acc : register(t0);
RWStructuredBuffer<float4> Pos : register(u0);
RWStructuredBuffer<float4> Vel : register(u1);

groupshared float4 sumMomentum[256];
groupshared float3 sumMoment[256];

[numthreads(256, 1, 1)]
void CSMain(uint3 gid : SV_GroupID, uint3 lid : SV_GroupThreadID)
{
    const uint  n     = (uint)(d[0].w + 0.5f);
    const uint  self  = (uint)((gid.x == 0 ? d[1].x : d[1].y) + 0.5f);
    const uint  other = (uint)((gid.x == 0 ? d[1].y : d[1].x) + 0.5f);
    const float dt    = d[0].x;
    const float eps2  = d[0].y;
    const float4 bp = Pos[self];
    const float4 bv = Vel[self];
    const float4 op = Pos[other];
    const float3 bu = bv.xyz - Acc[self].xyz * (0.5f * dt);   // kara deliğin drift (yarım adım) hızı
    const float  jc = d[1].z * bp.w;                          // J_kritik = 4GM/c

    float4 mom = float4(0, 0, 0, 0);
    float3 mx = float3(0, 0, 0);
    if (bp.w > 0.0f)
    {
        for (uint i = lid.x; i < n; i += 256)
        {
            if (i == self || i == other) continue;
            const float4 p = Pos[i];
            if (p.w <= 0.0f) continue;
            const float4 v = Vel[i];
            const float3 u  = v.xyz - Acc[i].xyz * (0.5f * dt) - bu;  // drift sırasındaki bağıl hız
            const float3 d1 = p.xyz - bp.xyz;                         // adım sonu bağıl konum
            const float3 d0 = d1 - u * dt;                            // adım başı bağıl konum
            const float s0 = dot(d0, u);
            if (!(s0 < 0.0f && dot(d1, u) >= 0.0f)) continue;         // en yakın geçiş bu adımda
            const float uu = max(dot(u, u), 1e-30f);
            if (dot(d0, d0) - s0 * s0 / uu > eps2) continue;          // en yakın geçiş çözülmüş: r_min > ε
            const float3 j = cross(d1, u);
            if (dot(j, j) >= jc * jc) continue;                       // J < 4GM/c: olay ufkuna düşer
            if (op.w > 0.0f)
            {
                const float3 dq = p.xyz - op.xyz;
                if (dot(dq, dq) < dot(d1, d1)) continue;              // öteki kara delik daha yakın: onun taraması karar verir
            }
            mom += float4(p.w * v.xyz, p.w);
            mx += p.w * p.xyz;
            Pos[i] = float4(p.xyz, 0.0f);
            Vel[i] = float4(v.xyz, (float)((uint)(v.w + 0.5f) | 8u));
        }
    }
    sumMomentum[lid.x] = mom;
    sumMoment[lid.x] = mx;
    GroupMemoryBarrierWithGroupSync();
    for (uint stride = 128; stride > 0; stride >>= 1)
    {
        if (lid.x < stride)
        {
            sumMomentum[lid.x] += sumMomentum[lid.x + stride];
            sumMoment[lid.x] += sumMoment[lid.x + stride];
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if (lid.x == 0 && sumMomentum[0].w > 0.0f)
    {
        const float m = bp.w + sumMomentum[0].w;
        Pos[self] = float4((bp.w * bp.xyz + sumMoment[0]) / m, m);
        Vel[self] = float4((bp.w * bv.xyz + sumMomentum[0].xyz) / m, bv.w);
    }
}
)hlsl";

        const char* GlslLossCone = R"glsl(#version 430 core
layout(local_size_x = 256) in;
layout(std430, binding = 0) readonly buffer AccBuf { vec4 Acc[]; };
layout(std430, binding = 4)          buffer PosBuf { vec4 Pos[]; };
layout(std430, binding = 5)          buffer VelBuf { vec4 Vel[]; };
uniform vec4 u_Data[16];

shared vec4 sumMomentum[256];
shared vec3 sumMoment[256];

// Görelilik kayıp konisi: J < 4GM/c (Shapiro & Teukolsky 1983, §12.4). Ayrıntı HLSL sürümünde.
void main()
{
    uint  n     = uint(u_Data[0].w + 0.5);
    uint  lid   = gl_LocalInvocationID.x;
    uint  self  = uint((gl_WorkGroupID.x == 0u ? u_Data[1].x : u_Data[1].y) + 0.5);
    uint  other = uint((gl_WorkGroupID.x == 0u ? u_Data[1].y : u_Data[1].x) + 0.5);
    float dt    = u_Data[0].x;
    float eps2  = u_Data[0].y;
    vec4 bp = Pos[self];
    vec4 bv = Vel[self];
    vec4 op = Pos[other];
    vec3 bu = bv.xyz - Acc[self].xyz * (0.5 * dt);
    float jc = u_Data[1].z * bp.w;

    vec4 mom = vec4(0.0);
    vec3 mx = vec3(0.0);
    if (bp.w > 0.0)
    {
        for (uint i = lid; i < n; i += 256u)
        {
            if (i == self || i == other) continue;
            vec4 p = Pos[i];
            if (p.w <= 0.0) continue;
            vec4 v = Vel[i];
            vec3 u  = v.xyz - Acc[i].xyz * (0.5 * dt) - bu;
            vec3 d1 = p.xyz - bp.xyz;
            vec3 d0 = d1 - u * dt;
            float s0 = dot(d0, u);
            if (!(s0 < 0.0 && dot(d1, u) >= 0.0)) continue;
            float uu = max(dot(u, u), 1e-30);
            if (dot(d0, d0) - s0 * s0 / uu > eps2) continue;
            vec3 j = cross(d1, u);
            if (dot(j, j) >= jc * jc) continue;
            if (op.w > 0.0)
            {
                vec3 dq = p.xyz - op.xyz;
                if (dot(dq, dq) < dot(d1, d1)) continue;
            }
            mom += vec4(p.w * v.xyz, p.w);
            mx += p.w * p.xyz;
            Pos[i] = vec4(p.xyz, 0.0);
            Vel[i] = vec4(v.xyz, float(uint(v.w + 0.5) | 8u));
        }
    }
    sumMomentum[lid] = mom;
    sumMoment[lid] = mx;
    memoryBarrierShared();
    barrier();
    for (uint stride = 128u; stride > 0u; stride >>= 1u)
    {
        if (lid < stride)
        {
            sumMomentum[lid] += sumMomentum[lid + stride];
            sumMoment[lid] += sumMoment[lid + stride];
        }
        memoryBarrierShared();
        barrier();
    }
    if (lid == 0u && sumMomentum[0].w > 0.0)
    {
        float m = bp.w + sumMomentum[0].w;
        Pos[self] = vec4((bp.w * bp.xyz + sumMoment[0]) / m, m);
        Vel[self] = vec4((bp.w * bv.xyz + sumMomentum[0].xyz) / m, bv.w);
    }
}
)glsl";

        const char* HlslDraw = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
StructuredBuffer<float4> Pos : register(t0);
StructuredBuffer<float4> Vel : register(t1);

struct VSOutput { float4 Position : SV_POSITION; float2 Corner : TEXCOORD0; float3 Color : COLOR0; float Marker : TEXCOORD1; };

static const float2 Corners[6] = { float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1) };

// Vertex pulling: her parçacık 6 köşeli bir ekran-hizalı kare; köşeler SV_VertexID'den türetilir.
VSOutput VSMain(uint id : SV_VertexID)
{
    const bool  markerPass = d[9].x > 0.5f;   // 1: yalnızca iki kara deliğin işaretçisi
    const uint  p = markerPass ? (uint)(((id / 6) == 0 ? d[9].y : d[9].z) + 0.5f) : id / 6;
    const float2 c = Corners[id % 6];
    const float4 P = Pos[p];
    const float4 V = Vel[p];
    const uint  tag = (uint)(V.w + 0.5f);
    const bool  hole = (tag & 2u) != 0;
    const bool  dead = (tag & 8u) != 0;
    const bool  dark = (tag & 16u) != 0;      // karanlık madde: ışık yaymaz

    VSOutput o;
    // Matrisler column-major; float4x4(c0..c3) transpoz kurar, bu yüzden mul(v, M^T) == M * v.
    float4 clip = mul(float4(P.xyz, 1.0f), float4x4(d[0], d[1], d[2], d[3]));
    float radius = markerPass ? d[7].y : (hole ? 0.0f : d[4].x);   // kara delik ışık yaymaz
    if (dead || (dark && d[10].x < 0.5f)) radius = 0.0f;
    clip.xy += c * radius * 2.0f / d[4].zw * clip.w;  // piksel sabit boyut: noktasal kaynak
    clip.z = clip.z * 0.5f + clip.w * 0.5f;           // GL [-1,1] -> D3D [0,1]
    o.Position = clip;
    o.Corner = c;
    o.Marker = markerPass ? 1.0f : 0.0f;

    float3 color;
    if (d[5].w < 0.5f) color = (tag & 32u) ? d[11].rgb : ((tag & 1u) ? d[6].rgb : d[5].rgb);
    else               color = lerp(d[5].rgb, d[6].rgb, saturate(length(V.xyz) / d[6].w));
    if (dark) color *= d[10].y;
    o.Color = markerPass ? d[8].rgb : color * d[4].y;
    return o;
}

float4 PSMain(VSOutput i) : SV_TARGET
{
    const float r2 = dot(i.Corner, i.Corner);
    if (r2 > 1.0f) discard;
    if (i.Marker > 0.5f)
    {
        // Kara delik ışık yaymaz: yalnızca konumunu gösteren ince bir halka işaretçisi (alfa karışımı, üstte).
        const float r = sqrt(r2) - 0.8f;
        const float k = exp(-r * r * 78.0f);
        if (k < 0.2f) discard;
        return float4(i.Color, k);
    }
    return float4(i.Color * exp(-r2 * 3.125f), 1.0f);  // yıldız: Gauss PSF, σ = yarıçap / 2.5
}
)hlsl";

        const char* GlslDrawVertex = R"glsl(#version 430 core
layout(std430, binding = 0) readonly buffer PosBuf { vec4 Pos[]; };
layout(std430, binding = 1) readonly buffer VelBuf { vec4 Vel[]; };
uniform vec4 u_Data[16];
out vec2 v_Corner;
out vec3 v_Color;
out float v_Marker;

const vec2 Corners[6] = vec2[6](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));

void main()
{
    bool markerPass = u_Data[9].x > 0.5;
    int  p = markerPass ? int((gl_VertexID / 6 == 0 ? u_Data[9].y : u_Data[9].z) + 0.5) : gl_VertexID / 6;
    vec2 c = Corners[gl_VertexID % 6];
    vec4 P = Pos[p];
    vec4 V = Vel[p];
    uint tag  = uint(V.w + 0.5);
    bool hole = (tag & 2u) != 0u;
    bool dead = (tag & 8u) != 0u;
    bool dark = (tag & 16u) != 0u;

    vec4 clip = mat4(u_Data[0], u_Data[1], u_Data[2], u_Data[3]) * vec4(P.xyz, 1.0);
    float radius = markerPass ? u_Data[7].y : (hole ? 0.0 : u_Data[4].x);
    if (dead || (dark && u_Data[10].x < 0.5)) radius = 0.0;
    clip.xy += c * radius * 2.0 / u_Data[4].zw * clip.w;
    gl_Position = clip;
    v_Corner = c;
    v_Marker = markerPass ? 1.0 : 0.0;

    vec3 color;
    if (u_Data[5].w < 0.5) color = (tag & 32u) != 0u ? u_Data[11].rgb : ((tag & 1u) != 0u ? u_Data[6].rgb : u_Data[5].rgb);
    else                   color = mix(u_Data[5].rgb, u_Data[6].rgb, clamp(length(V.xyz) / u_Data[6].w, 0.0, 1.0));
    if (dark) color *= u_Data[10].y;
    v_Color = markerPass ? u_Data[8].rgb : color * u_Data[4].y;
}
)glsl";

        const char* GlslDrawFragment = R"glsl(#version 430 core
in vec2 v_Corner;
in vec3 v_Color;
in float v_Marker;
out vec4 FragColor;

void main()
{
    float r2 = dot(v_Corner, v_Corner);
    if (r2 > 1.0) discard;
    if (v_Marker > 0.5)
    {
        float r = sqrt(r2) - 0.8;   // kara delik işaretçisi (ışık yaymaz; yalnızca konum)
        float k = exp(-r * r * 78.0);
        if (k < 0.2) discard;
        FragColor = vec4(v_Color, k);
        return;
    }
    FragColor = vec4(v_Color * exp(-r2 * 3.125), 1.0);   // yıldız: Gauss PSF
}
)glsl";

        void SetVec4(DrawConstants& c, int slot, float x, float y, float z, float w)
        {
            float* p = c.data.data() + slot * 4;
            p[0] = x; p[1] = y; p[2] = z; p[3] = w;
        }

        float SrgbToLinear(float c) // IEC 61966-2-1
        {
            return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
        }

        struct V3
        {
            double x = 0, y = 0, z = 0;
            V3 operator+(const V3& o) const { return { x + o.x, y + o.y, z + o.z }; }
            V3 operator-(const V3& o) const { return { x - o.x, y - o.y, z - o.z }; }
            V3 operator*(double s) const { return { x * s, y * s, z * s }; }
        };
        V3 Cross(const V3& a, const V3& b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
        double Dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
        V3 Normalize(const V3& v) { const double l = std::sqrt(Dot(v, v)); return l > 0 ? v * (1.0 / l) : V3{ 0, 1, 0 }; }
        V3 RotateX(const V3& v, double a) { return { v.x, v.y * std::cos(a) - v.z * std::sin(a), v.y * std::sin(a) + v.z * std::cos(a) }; }

        struct Float4 { float x, y, z, w; };

        constexpr uint32_t TagSecondGalaxy = 1, TagBlackHole = 2, TagBulge = 4, TagHalo = 16, TagThirdGalaxy = 32;

        // Tek bir galaksinin denge modeli (G = 1): kara delik + Hernquist bulge + üstel disk.
        struct GalaxyModel
        {
            double blackHoleMass = 0.0, bulgeMass = 0.0, bulgeScale = 0.0, diskMass = 0.0, scaleLength = 0.0, scaleHeight = 0.0, softening = 0.0, toomreQ = 0.0;
            // Hernquist 1990 karanlık madde halosu (Springel, Di Matteo & Hernquist 2005, §2.1); haloCut yarıçapında kesilir.
            double haloMass = 0.0, haloScale = 1.0, haloCut = 0.0;

            double HaloEnclosed(double r) const // M(<r) = M_H r² / (r + a)², r <= r_cut
            {
                if (haloMass <= 0.0) return 0.0;
                const double x = std::min(r, haloCut);
                return haloMass * x * x / ((x + haloScale) * (x + haloScale));
            }

            double SurfaceDensity(double R) const // Σ(R) = Σ0 exp(-R/R_d), Σ0 = M_d / (2π R_d^2)
            {
                return diskMass / (2.0 * Pi * scaleLength * scaleLength) * std::exp(-R / scaleLength);
            }

            double CircularVelocity2(double R) const
            {
                R = std::max(R, 1e-5);
                // Freeman 1970 (B&T 2.165): v^2 = 4πGΣ0 R_d y^2 [I0K0 - I1K1], y = R / (2 R_d)
                const double y = R / (2.0 * scaleLength);
                const double disk = 2.0 * diskMass / scaleLength * y * y *
                    (std::cyl_bessel_i(0.0, y) * std::cyl_bessel_k(0.0, y) - std::cyl_bessel_i(1.0, y) * std::cyl_bessel_k(1.0, y));
                // Plummer-yumuşatılmış kara delik: v^2 = G M R^2 / (R^2 + ε^2)^(3/2)
                const double hole = blackHoleMass * R * R / std::pow(R * R + softening * softening, 1.5);
                // Hernquist 1990: M(<r) = M r^2 / (r + a)^2  ->  v^2 = G M r / (r + a)^2
                const double bulge = bulgeMass * R / ((R + bulgeScale) * (R + bulgeScale));
                const double halo = HaloEnclosed(R) / R;   // küresel: v² = G M(<r) / r
                return disk + hole + bulge + halo;
            }

            double Omega2(double R) const { return CircularVelocity2(R) / (R * R); }

            double Kappa(double R) const // κ^2 = R dΩ^2/dR + 4Ω^2 (B&T 3.80)
            {
                const double h = std::max(1e-4, R * 1e-3);
                const double lo = std::max(R - h, 1e-6);
                const double dOmega2 = (Omega2(R + h) - Omega2(lo)) / (R + h - lo);
                return std::sqrt(std::max(R * dOmega2 + 4.0 * Omega2(R), 1e-12));
            }

            double SigmaR(double R) const // Toomre 1964: Q = σR κ / (3.36 G Σ)
            {
                const double s = toomreQ * 3.36 * SurfaceDensity(R) / Kappa(R);
                // Merkezde Σ/κ oranı dairesel hızı aşabilir; dağılım dairesel hızla sınırlandırılır (Hernquist 1993, §2.3).
                return std::min(s, std::sqrt(CircularVelocity2(R)));
            }

            // Küresel kapalı toplam kütle (bulge Jeans denklemi için; disk küresel dağılmış kabul edilir).
            double EnclosedMass(double r) const
            {
                const double x = r / scaleLength;
                return blackHoleMass + bulgeMass * r * r / ((r + bulgeScale) * (r + bulgeScale))
                    + diskMass * (1.0 - (1.0 + x) * std::exp(-x)) + HaloEnclosed(r);
            }
        };

        // İzotropik Jeans denklemi (B&T 4.215): ρ σ²(r) = ∫_r^∞ ρ(r') G M(<r') / r'^2 dr',
        // ve kaçış hızı için küresel potansiyel Ψ(r) = ∫_r^∞ G M(<r') / r'^2 dr'. Logaritmik ızgarada tablolanır.
        struct BulgeJeansTable
        {
            std::vector<double> logR, sigma2, psi;

            void Build(const GalaxyModel& m) { Build(m, m.bulgeMass, m.bulgeScale, 1e30); }

            // Bileşen: kütle M, ölçek a, rCut'ta kesilmiş Hernquist yoğunluğu; potansiyel modelin tüm kütlesinden.
            void Build(const GalaxyModel& m, double componentMass, double componentScale, double rCut)
            {
                const int n = 600;
                const double rMin = 1e-4 * componentScale, rMax = 2000.0 * componentScale;
                logR.resize(n); sigma2.resize(n); psi.resize(n);
                std::vector<double> r(n), rho(n), integrand(n), force(n);
                for (int i = 0; i < n; ++i)
                {
                    logR[i] = std::log(rMin) + (std::log(rMax) - std::log(rMin)) * i / (n - 1);
                    r[i] = std::exp(logR[i]);
                    const double a = componentScale;
                    rho[i] = r[i] > rCut ? 0.0 : componentMass * a / (2.0 * Pi * r[i] * std::pow(r[i] + a, 3.0)); // Hernquist yoğunluğu
                    force[i] = m.EnclosedMass(r[i]) / (r[i] * r[i]);
                    integrand[i] = rho[i] * force[i];
                }
                double accRho = 0.0, accPsi = m.EnclosedMass(rMax) / rMax; // tablo dışı: nokta kütle kuyruğu
                sigma2[n - 1] = 0.0;
                psi[n - 1] = accPsi;
                for (int i = n - 2; i >= 0; --i) // dışarıdan içeri yamuk kuralı
                {
                    const double dr = r[i + 1] - r[i];
                    accRho += 0.5 * (integrand[i] + integrand[i + 1]) * dr;
                    accPsi += 0.5 * (force[i] + force[i + 1]) * dr;
                    sigma2[i] = rho[i] > 0.0 ? accRho / rho[i] : 0.0;
                    psi[i] = accPsi;
                }
            }

            void Lookup(double r, double& s2, double& p) const
            {
                const double x = std::clamp(std::log(r), logR.front(), logR.back());
                const double t = (x - logR.front()) / (logR.back() - logR.front()) * (logR.size() - 1);
                const size_t i = std::min(static_cast<size_t>(t), logR.size() - 2);
                const double f = t - i;
                s2 = sigma2[i] * (1 - f) + sigma2[i + 1] * f;
                p = psi[i] * (1 - f) + psi[i + 1] * f;
            }
        };

        // Bileşenler sırayla yazılır: [kara delik], bulge, disk, halo.
        void BuildGalaxyParts(std::vector<Float4>& pos, std::vector<Float4>& vel, uint32_t first, const GalaxyModel& model,
            double cutoff, bool hasBlackHole, uint32_t bulgeCount, uint32_t diskCount, uint32_t haloCount,
            const V3& center, const V3& velocity, const V3& normal, uint32_t galaxyTag, std::mt19937& rng)
        {
            std::uniform_real_distribution<double> uniform(1e-9, 1.0 - 1e-9);
            std::normal_distribution<double> gauss(0.0, 1.0);

            const V3 n = Normalize(normal);
            const V3 helper = std::fabs(n.x) < 0.9 ? V3{ 1, 0, 0 } : V3{ 0, 1, 0 };
            const V3 e1 = Normalize(helper - n * Dot(helper, n));
            const V3 e2 = Cross(n, e1); // e1 x e2 = n: dönüş açısal momentumu n yönünde

            if (hasBlackHole)
            {
                pos[first] = { float(center.x), float(center.y), float(center.z), float(model.blackHoleMass) };
                vel[first] = { float(velocity.x), float(velocity.y), float(velocity.z), float(galaxyTag | TagBlackHole) };
            }
            const uint32_t base = first + (hasBlackHole ? 1u : 0u);

            // Hernquist bulge: M(<r)/M = s², s = r/(r+a)  ->  r = a s / (1 - s); 40a'da kesilir.
            if (bulgeCount > 0)
            {
                BulgeJeansTable jeans;
                jeans.Build(model);
                const double bulgeParticleMass = model.bulgeMass / bulgeCount;
                for (uint32_t k = 0; k < bulgeCount; ++k)
                {
                    double r;
                    do { const double s = std::sqrt(uniform(rng)); r = model.bulgeScale * s / (1.0 - s); } while (r > 40.0 * model.bulgeScale);
                    const double cosT = 2.0 * uniform(rng) - 1.0, sinT = std::sqrt(1.0 - cosT * cosT), phi = 2.0 * Pi * uniform(rng);
                    const V3 dir{ sinT * std::cos(phi), sinT * std::sin(phi), cosT };
                    double s2, psi;
                    jeans.Lookup(r, s2, psi);
                    const double sigma = std::sqrt(std::max(s2, 0.0));
                    const double vEscape = std::sqrt(2.0 * psi);
                    V3 v;
                    do { v = V3{ gauss(rng), gauss(rng), gauss(rng) } * sigma; } while (std::sqrt(Dot(v, v)) > 0.95 * vEscape); // Hernquist 1993
                    const V3 p = center + dir * r;
                    const V3 w = velocity + v;
                    pos[base + k] = { float(p.x), float(p.y), float(p.z), float(bulgeParticleMass) };
                    vel[base + k] = { float(w.x), float(w.y), float(w.z), float(galaxyTag | TagBulge) };
                }
            }

            const double particleMass = model.diskMass / double(diskCount);
            for (uint32_t k = 0; k < diskCount; ++k)
            {
                // Üstel diskte R/R_d ~ Gamma(2, 1): iki üstel değişkenin toplamı (kütle profili 1 - (1+x)e^-x)
                double x;
                do { x = -std::log(uniform(rng)) - std::log(uniform(rng)); } while (x > cutoff);
                const double R = x * model.scaleLength;
                const double phi = 2.0 * Pi * uniform(rng);
                const double z = model.scaleHeight * std::atanh(2.0 * uniform(rng) - 1.0); // ρ ∝ sech^2(z/z0)

                const double vc2 = model.CircularVelocity2(R);
                const double omega = std::sqrt(vc2) / std::max(R, 1e-5);
                const double kappa = model.Kappa(R);
                const double sigmaR = model.SigmaR(R);
                const double sigmaPhi = sigmaR * kappa / (2.0 * omega);                                 // B&T 3.100
                const double sigmaZ = std::sqrt(Pi * model.SurfaceDensity(R) * model.scaleHeight);       // Spitzer 1942

                // Asimetrik sürüklenme (B&T 4.228): v̄φ^2 = vc^2 + σR^2 (1 - σφ^2/σR^2 + dln(Σ σR^2)/dlnR)
                const double h = std::max(1e-4, R * 1e-3);
                auto lnF = [&](double r) { const double s = model.SigmaR(r); return std::log(model.SurfaceDensity(r) * s * s + 1e-30); };
                const double lo = std::max(R - h, 1e-6);
                const double dlnF = R * (lnF(R + h) - lnF(lo)) / (R + h - lo);
                const double vPhiMean2 = vc2 + sigmaR * sigmaR * (1.0 - (sigmaPhi * sigmaPhi) / std::max(sigmaR * sigmaR, 1e-30) + dlnF);
                const double vPhi = std::sqrt(std::max(vPhiMean2, 0.0)) + sigmaPhi * gauss(rng);
                const double vR = sigmaR * gauss(rng);
                const double vZ = sigmaZ * gauss(rng);

                const V3 radial = e1 * std::cos(phi) + e2 * std::sin(phi);
                const V3 tangential = e1 * (-std::sin(phi)) + e2 * std::cos(phi);
                const V3 p = center + radial * R + n * z;
                const V3 v = velocity + radial * vR + tangential * vPhi + n * vZ;
                const uint32_t index = base + bulgeCount + k;
                pos[index] = { float(p.x), float(p.y), float(p.z), float(particleMass) };
                vel[index] = { float(v.x), float(v.y), float(v.z), float(galaxyTag) };
            }

            // Hernquist halo: M(<r)/M(<r_cut) = (s/s_cut)², s = r/(r+a) -> r = a s/(1-s). Hızlar izotropik Jeans
            // denkleminden (tüm bileşenlerin kütlesiyle), kaçış hızının 0,95'iyle sınırlı (Hernquist 1993, §2.2).
            if (haloCount > 0)
            {
                BulgeJeansTable jeans;
                jeans.Build(model, model.haloMass, model.haloScale, model.haloCut);
                const double sCut = model.haloCut / (model.haloCut + model.haloScale);
                const double haloParticleMass = model.HaloEnclosed(model.haloCut) / haloCount;
                for (uint32_t k = 0; k < haloCount; ++k)
                {
                    const double sq = sCut * std::sqrt(uniform(rng));
                    const double r = model.haloScale * sq / (1.0 - sq);
                    const double cosT = 2.0 * uniform(rng) - 1.0, sinT = std::sqrt(1.0 - cosT * cosT), phi = 2.0 * Pi * uniform(rng);
                    const V3 dir{ sinT * std::cos(phi), sinT * std::sin(phi), cosT };
                    double s2, psi;
                    jeans.Lookup(r, s2, psi);
                    const double sigma = std::sqrt(std::max(s2, 0.0));
                    const double vEscape = std::sqrt(2.0 * psi);
                    V3 v;
                    do { v = V3{ gauss(rng), gauss(rng), gauss(rng) } * sigma; } while (std::sqrt(Dot(v, v)) > 0.95 * vEscape);
                    const V3 p = center + dir * r;
                    const V3 w = velocity + v;
                    const uint32_t index = base + bulgeCount + diskCount + k;
                    pos[index] = { float(p.x), float(p.y), float(p.z), float(haloParticleMass) };
                    vel[index] = { float(w.x), float(w.y), float(w.z), float(galaxyTag | TagHalo) };
                }
            }
        }

        void BuildGalaxy(std::vector<Float4>& pos, std::vector<Float4>& vel, uint32_t first, uint32_t count,
            const GalaxyModel& model, double cutoff, float bulgeFraction, const V3& center, const V3& velocity,
            const V3& normal, uint32_t galaxyTag, std::mt19937& rng)
        {
            const uint32_t bulgeCount = std::min(count - 2, static_cast<uint32_t>(std::lround((count - 1) * bulgeFraction)));
            const uint32_t diskCount = count - 1 - bulgeCount;
            BuildGalaxyParts(pos, vel, first, model, cutoff, true, bulgeCount, diskCount, 0, center, velocity, normal, galaxyTag, rng);
        }
    }

    void NBodySimulation::Initialize(Renderer& renderer)
    {
        m_renderer = &renderer;
        if (!renderer.SupportsCompute())
        {
            throw std::runtime_error("N-cisim simulasyonu compute shader gerektirir (D3D11 veya OpenGL 4.3). Cihaz: " + renderer.GetDeviceDescription());
        }
        const bool hlsl = renderer.GetBackendType() == BackendType::DirectX11;
        const ShaderLanguage language = hlsl ? ShaderLanguage::HLSL : ShaderLanguage::GLSL;

        m_forceShader = renderer.CreateComputeShader({ language, hlsl ? HlslForce : GlslForce, "NBody Force (GPU Gems 3 ch.31)" });
        m_driftShader = renderer.CreateComputeShader({ language, hlsl ? HlslDrift : GlslDrift, "NBody Kick-Drift" });
        m_accreteShader = renderer.CreateComputeShader({ language, hlsl ? HlslAccrete : GlslAccrete, "NBody Sink Accretion" });
        m_mergeShader = renderer.CreateComputeShader({ language, hlsl ? HlslMerge : GlslMerge, "NBody Black Hole Merger" });
        m_lossConeShader = renderer.CreateComputeShader({ language, hlsl ? HlslLossCone : GlslLossCone, "NBody Relativistic Loss Cone" });

        ShaderDescription draw;
        draw.language = language;
        draw.vertexSource = hlsl ? HlslDraw : GlslDrawVertex;
        draw.fragmentOrPixelSource = hlsl ? HlslDraw : GlslDrawFragment;
        draw.debugName = "NBody Stars";
        draw.usesVertexInput = false;
        m_drawShader = renderer.CreateShader(draw);
    }

    void NBodySimulation::Shutdown()
    {
        m_positions.reset();
        m_velocities.reset();
        m_accelerations.reset();
        m_forceShader.reset();
        m_driftShader.reset();
        m_accreteShader.reset();
        m_mergeShader.reset();
        m_lossConeShader.reset();
        m_drawShader.reset();
        m_count = 0;
        m_renderer = nullptr;
    }

    void NBodySimulation::CreateBuffers(const void* positions, const void* velocities, const void* accelerations, uint32_t count)
    {
        auto makeBuffer = [&](const void* data, const char* name) {
            GpuBufferDescription d;
            d.elementSize = sizeof(Float4);
            d.elementCount = count;
            d.unorderedAccess = true;
            d.initialData = data;
            d.debugName = name;
            return m_renderer->CreateGpuBuffer(d);
        };
        m_positions = makeBuffer(positions, "NBody Positions");
        m_velocities = makeBuffer(velocities, "NBody Velocities");
        m_accelerations = makeBuffer(accelerations, "NBody Accelerations");
        m_count = count;
    }

    void NBodySimulation::Reset(const GalaxyCollisionSetup& setup)
    {
        const uint32_t count = std::max(4u * GroupSize, (setup.particleCount + GroupSize - 1) / GroupSize * GroupSize);
        const uint32_t count1 = count / 2;
        const uint32_t count2 = count - count1;
        const double G = 1.0;

        GalaxyModel model1{ setup.blackHoleMass, setup.bulgeMass, setup.bulgeScale, setup.diskMass, setup.diskScaleLength,
            setup.diskScaleHeight, setup.softening, setup.toomreQ };
        GalaxyModel model2 = model1;
        model2.blackHoleMass *= setup.massRatio;
        model2.bulgeMass *= setup.massRatio;
        model2.diskMass *= setup.massRatio;
        // Aynı yüzey yoğunluğu ölçeklemesi için uzunluklar kütlenin kareköküyle ölçeklenir (sabit Σ0).
        model2.scaleLength *= std::sqrt(setup.massRatio);
        model2.bulgeScale *= std::sqrt(setup.massRatio);

        // Parabolik karşılaşma (TT72): bağıl yörünge, toplam kütle M ile Kepler problemi, e = 1.
        const double m1 = model1.blackHoleMass + model1.bulgeMass + model1.diskMass;
        const double m2 = model2.blackHoleMass + model2.bulgeMass + model2.diskMass;
        const double M = m1 + m2;
        const double q = setup.pericenter;
        const double r0 = std::max<double>(setup.initialSeparation, q * 1.01);
        const double f0 = -std::acos(std::clamp(2.0 * q / r0 - 1.0, -1.0, 1.0)); // r = 2q / (1 + cos f)
        const double k = std::sqrt(G * M / (2.0 * q));                          // sqrt(GM/p), p = 2q
        const V3 radial{ std::cos(f0), 0, std::sin(f0) };
        const V3 tangential{ -std::sin(f0), 0, std::cos(f0) };
        const V3 relPos = radial * r0;
        const V3 relVel = radial * (k * std::sin(f0)) + tangential * (k * (1.0 + std::cos(f0)));
        const V3 orbitNormal = Normalize(Cross(relPos, relVel));

        const V3 c1 = relPos * (-m2 / M), c2 = relPos * (m1 / M);
        const V3 v1 = relVel * (-m2 / M), v2 = relVel * (m1 / M);
        const V3 n1 = RotateX(orbitNormal, setup.inclination1Deg * Pi / 180.0);
        const V3 n2 = RotateX(orbitNormal, setup.inclination2Deg * Pi / 180.0);

        std::vector<Float4> positions(count), velocities(count), zeros(count, Float4{ 0, 0, 0, 0 });
        std::mt19937 rng(setup.seed);
        BuildGalaxy(positions, velocities, 0, count1, model1, setup.diskCutoff, setup.bulgeParticleFraction, c1, v1, n1, 0, rng);
        BuildGalaxy(positions, velocities, count1, count2, model2, setup.diskCutoff, setup.bulgeParticleFraction, c2, v2, n2, TagSecondGalaxy, rng);

        CreateBuffers(positions.data(), velocities.data(), zeros.data(), count);
        m_blackHoleIndex[0] = 0;
        m_blackHoleIndex[1] = count1;
        m_blackHoles[0] = {};
        m_blackHoles[1] = {};
        m_blackHoles[0].initialMass = static_cast<float>(model1.blackHoleMass);
        m_blackHoles[1].initialMass = static_cast<float>(model2.blackHoleMass);
        m_mergeTime = -1.0;
        m_softening = setup.softening;
        {
            const GalaxyModel* models[2] = { &model1, &model2 };
            const uint32_t counts[2] = { count1, count2 };
            for (int g = 0; g < 2; ++g)
            {
                const uint32_t bulgeCount = std::min(counts[g] - 2, static_cast<uint32_t>(std::lround((counts[g] - 1) * setup.bulgeParticleFraction)));
                m_bulgeParticleMass[g] = bulgeCount > 0 ? static_cast<float>(models[g]->bulgeMass / bulgeCount) : 0.0f;
            }
        }
        m_time = 0.0;
        m_steps = 0;
        m_sceneRadius = static_cast<float>(r0 * 0.5 + setup.diskCutoff * std::max(model1.scaleLength, model2.scaleLength));

        DispatchForces(0.0f); // a(x0): ilk adımın ilk yarım kick'i için
        UpdateBlackHoleInfo();
    }

    LocalGroupSetup LocalGroupSetup::Canonical()
    {
        // van der Marel ve ark. 2012, ApJ 753, 9 (Paper III), kanonik model.
        LocalGroupSetup s;
        LocalGroupGalaxy& mw = s.galaxies[0];
        mw.name = "Samanyolu";
        mw.virialMassMsun = 1.5e12; mw.concentration = 9.56; mw.haloScaleKpc = 62.5;              // Tablo 2, §3.1
        mw.diskMassMsun = 0.75e11; mw.diskScaleKpc = 3.0; mw.diskHeightKpc = 0.3;                // Tablo 2, Tablo 1
        mw.bulgeMassMsun = 1.0e10; mw.bulgeEffectiveKpc = 0.6;                                     // Tablo 1
        mw.blackHoleMassMsun = 4.1e6;                                                              // §2.1 (Gültekin ve ark. 2009)
        mw.spin[0] = 0; mw.spin[1] = 0; mw.spin[2] = -1;                                           // §3.2: Güneş X-Y'de saat yönünde döner
        mw.particleWeight[0] = 500000; mw.particleWeight[1] = 750000; mw.particleWeight[2] = 100000; // Tablo 1

        LocalGroupGalaxy& m31 = s.galaxies[1];
        m31.name = "Andromeda (M31)";
        m31.virialMassMsun = 1.5e12; m31.concentration = 9.56; m31.haloScaleKpc = 62.5;
        m31.diskMassMsun = 1.2e11; m31.diskScaleKpc = 5.0; m31.diskHeightKpc = 0.5;
        m31.bulgeMassMsun = 1.9e10; m31.bulgeEffectiveKpc = 1.0;
        m31.blackHoleMassMsun = 1.5e8;                                                             // §2.1
        m31.positionKpc[0] = -378.9; m31.positionKpc[1] = 612.7; m31.positionKpc[2] = -283.1;     // §3.4
        m31.velocityKms[0] = 72.6; m31.velocityKms[1] = -69.7; m31.velocityKms[2] = 50.9;         // Tablo 2
        m31.spin[0] = -0.412; m31.spin[1] = -0.767; m31.spin[2] = -0.492;                          // §3.2
        m31.particleWeight[0] = 500000; m31.particleWeight[1] = 1200000; m31.particleWeight[2] = 190000;

        LocalGroupGalaxy& m33 = s.galaxies[2];
        m33.name = "Üçgen (M33)";
        m33.virialMassMsun = 0.15e12; m33.concentration = 11.37; m33.haloScaleKpc = 24.9;
        m33.diskMassMsun = 0.09e11; m33.diskScaleKpc = 1.3; m33.diskHeightKpc = 0.13;
        m33.bulgeMassMsun = 0.0; m33.bulgeEffectiveKpc = 0.0;                                     // çekirdeksiz (Tablo 1)
        m33.blackHoleMassMsun = 0.0;                                                               // < 3e3 M☉ (§2.1): ihmal
        m33.positionKpc[0] = -476.1; m33.positionKpc[1] = 491.1; m33.positionKpc[2] = -412.9;     // §3.4
        m33.velocityKms[0] = 43.1; m33.velocityKms[1] = 101.3; m33.velocityKms[2] = 138.8;        // Tablo 2
        // Paper III dönme eksenini yalnızca gökyüzü geometrisiyle verir (Tablo 1: i = 52,9°, PA = 4,0°, yaklaşan taraf N,
        // yakın taraf W). Galaktosentrik vektöre çevrildi; aynı dönüşüm M31 geometrisinden makaledeki vektörü ~1° içinde verir.
        m33.spin[0] = 0.2529; m33.spin[1] = 0.8822; m33.spin[2] = -0.3973;
        m33.particleWeight[0] = 50000; m33.particleWeight[1] = 93000; m33.particleWeight[2] = 0;
        return s;
    }

    void NBodySimulation::ResetLocalGroup(const LocalGroupSetup& setup)
    {
        const PhysicalUnitSystem& u = setup.units;
        const double M0 = u.massMsun, L0 = u.lengthKpc, V0 = u.VelocityKms();
        const uint32_t count = std::max(4u * GroupSize, (setup.particleCount + GroupSize - 1) / GroupSize * GroupSize);

        // Parçacık sayıları Tablo 1 oranlarıyla: bileşenlerin parçacık kütle oranları makaledekiyle aynı kalır.
        int holes = 0;
        double totalWeight = 0.0;
        for (const LocalGroupGalaxy& g : setup.galaxies)
        {
            if (g.blackHoleMassMsun > 0.0) ++holes;
            for (double w : g.particleWeight) totalWeight += w;
        }
        if (holes != 2) throw std::runtime_error("Yerel Kume: tam olarak iki galakside kara delik olmali (izlenen kara delik sayisi 2).");
        uint32_t parts[3][3] = {};
        uint32_t assigned = 0;
        for (int g = 0; g < 3; ++g)
            for (int c = 0; c < 3; ++c)
            {
                parts[g][c] = static_cast<uint32_t>(std::llround((count - holes) * setup.galaxies[g].particleWeight[c] / totalWeight));
                assigned += parts[g][c];
            }
        parts[0][1] = static_cast<uint32_t>(int64_t(parts[0][1]) + int64_t(count - holes) - int64_t(assigned)); // yuvarlama artığı: MW diski

        // Kozmoloji (Klypin ve ark. 2011, Bolshoi): H0 = 70 km/s/Mpc, Ω_m = 0,27.
        // Δ_vir = 18π² + 82x - 39x², x = Ω_m - 1 (Bryan & Norman 1998, ApJ 495, 80; kritik yoğunluğa göre).
        const double G = PhysicalUnitSystem::GravitationalConstant;
        const double H = 0.070;                                  // km/s/kpc
        const double rhoCrit = 3.0 * H * H / (8.0 * Pi * G);     // M☉ / kpc³
        const double x = 0.27 - 1.0;
        const double deltaVir = 18.0 * Pi * Pi + 82.0 * x - 39.0 * x * x;

        GalaxyModel models[3];
        double galaxyMass[3] = {};
        for (int g = 0; g < 3; ++g)
        {
            const LocalGroupGalaxy& src = setup.galaxies[g];
            GalaxyModel& m = models[g];
            m = GalaxyModel{};
            m.blackHoleMass = src.blackHoleMassMsun / M0;
            m.bulgeMass = parts[g][2] > 0 ? src.bulgeMassMsun / M0 : 0.0;
            // R^1/4 bulge, aynı etkin yarıçaplı Hernquist profiliyle temsil edilir: R_e = 1,8153 a (Hernquist 1990, denklem 38).
            m.bulgeScale = std::max(src.bulgeEffectiveKpc / 1.8153, 1e-3) / L0;
            m.diskMass = src.diskMassMsun / M0;
            m.scaleLength = src.diskScaleKpc / L0;
            m.scaleHeight = src.diskHeightKpc / L0;
            m.softening = setup.softeningKpc / L0;
            m.toomreQ = setup.toomreQ;
            // Halo (Paper III §2.1; Paper II Ek A): M_vir,h = M_vir - M_d - M_b - M_KD. Hernquist ve NFW profillerinin
            // r -> 0 yoğunlukları eşitlenir: M_H / (2π a²) = M_vir,h / (4π r_s² f(c)), f(c) = ln(1+c) - c/(1+c), r_s = r_vir / c.
            const double rVir = std::cbrt(3.0 * src.virialMassMsun / (4.0 * Pi * deltaVir * rhoCrit));
            const double rs = rVir / src.concentration;
            const double c = src.concentration;
            const double f = std::log(1.0 + c) - c / (1.0 + c);
            const double haloVirial = src.virialMassMsun - src.diskMassMsun - src.bulgeMassMsun - src.blackHoleMassMsun;
            const double a = src.haloScaleKpc;
            m.haloMass = haloVirial * a * a / (2.0 * rs * rs * f) / M0;
            m.haloScale = a / L0;
            m.haloCut = setup.haloCutoff * a / L0;
            galaxyMass[g] = m.blackHoleMass + m.bulgeMass + m.diskMass + m.HaloEnclosed(m.haloCut);
        }

        // Kütle merkezi çerçevesi (Galaktosentrik başlangıç koşullarının yalnızca ötelenmesi; dinamiği değiştirmez).
        V3 centers[3], velocities[3], com{}, comVel{};
        double totalMass = 0.0;
        for (int g = 0; g < 3; ++g)
        {
            const LocalGroupGalaxy& src = setup.galaxies[g];
            centers[g] = V3{ src.positionKpc[0], src.positionKpc[1], src.positionKpc[2] } * (1.0 / L0);
            velocities[g] = V3{ src.velocityKms[0], src.velocityKms[1], src.velocityKms[2] } * (1.0 / V0);
            com = com + centers[g] * galaxyMass[g];
            comVel = comVel + velocities[g] * galaxyMass[g];
            totalMass += galaxyMass[g];
        }
        com = com * (1.0 / totalMass);
        comVel = comVel * (1.0 / totalMass);

        std::vector<Float4> positions(count), velocitiesOut(count), zeros(count, Float4{ 0, 0, 0, 0 });
        std::mt19937 rng(setup.seed);
        const uint32_t tags[3] = { 0u, TagSecondGalaxy, TagThirdGalaxy };
        uint32_t first = 0;
        int hole = 0;
        double sceneRadius = 0.0;
        for (int g = 0; g < 3; ++g)
        {
            const LocalGroupGalaxy& src = setup.galaxies[g];
            const bool hasHole = src.blackHoleMassMsun > 0.0;
            const V3 c = centers[g] - com, v = velocities[g] - comVel;
            BuildGalaxyParts(positions, velocitiesOut, first, models[g], setup.diskCutoff, hasHole, parts[g][2], parts[g][1], parts[g][0],
                c, v, V3{ src.spin[0], src.spin[1], src.spin[2] }, tags[g], rng);
            if (hasHole && hole < 2)
            {
                m_blackHoleIndex[hole] = first;
                m_blackHoles[hole] = {};
                m_blackHoles[hole].initialMass = static_cast<float>(models[g].blackHoleMass);
                m_bulgeParticleMass[hole] = parts[g][1] > 0 ? static_cast<float>(models[g].diskMass / parts[g][1]) : 0.0f; // ışıklı parçacık kütlesi
                ++hole;
            }
            first += (hasHole ? 1u : 0u) + parts[g][0] + parts[g][1] + parts[g][2];
            sceneRadius = std::max(sceneRadius, std::sqrt(Dot(c, c)) + setup.diskCutoff * models[g].scaleLength);
        }

        CreateBuffers(positions.data(), velocitiesOut.data(), zeros.data(), count);
        m_mergeTime = -1.0;
        m_softening = static_cast<float>(setup.softeningKpc / L0);
        m_time = 0.0;
        m_steps = 0;
        m_sceneRadius = static_cast<float>(sceneRadius);

        DispatchForces(0.0f); // a(x0)
        UpdateBlackHoleInfo();
    }

    void NBodySimulation::DispatchForces(float kickFactor)
    {
        ComputeDispatch d;
        d.shader = m_forceShader;
        d.readBuffers[0] = m_positions;
        d.writeBuffers[0] = m_velocities;
        d.writeBuffers[1] = m_accelerations;
        SetVec4(d.constants, 0, 0.0f, m_softening * m_softening, 1.0f, static_cast<float>(m_count));
        SetVec4(d.constants, 1, kickFactor, 0, 0, 0);
        d.groupsX = m_count / GroupSize;
        m_renderer->Dispatch(d);
    }

    void NBodySimulation::Step(const NBodyStepSettings& settings)
    {
        if (!IsReady() || settings.paused) return;
        const float dt = settings.timeStep;
        for (int s = 0; s < settings.stepsPerFrame; ++s)
        {
            // Kick (dt/2) + drift (dt): konumlar x(t + dt)
            ComputeDispatch drift;
            drift.shader = m_driftShader;
            drift.readBuffers[0] = m_accelerations;
            drift.writeBuffers[0] = m_positions;
            drift.writeBuffers[1] = m_velocities;
            SetVec4(drift.constants, 0, dt, 0, 0, static_cast<float>(m_count));
            drift.groupsX = m_count / GroupSize;
            m_renderer->Dispatch(drift);

            // a(x(t + dt)) + kick (dt/2)
            ComputeDispatch force;
            force.shader = m_forceShader;
            force.readBuffers[0] = m_positions;
            force.writeBuffers[0] = m_velocities;
            force.writeBuffers[1] = m_accelerations;
            SetVec4(force.constants, 0, dt, m_softening * m_softening, 1.0f, static_cast<float>(m_count));
            SetVec4(force.constants, 1, 1.0f, 0, 0, 0);
            force.groupsX = m_count / GroupSize;
            m_renderer->Dispatch(force);

            if (settings.blackHoleSinks && settings.captureModel == CaptureModel::RelativisticLossCone)
            {
                ComputeDispatch capture;
                capture.shader = m_lossConeShader;
                capture.readBuffers[0] = m_accelerations;
                capture.writeBuffers[0] = m_positions;
                capture.writeBuffers[1] = m_velocities;
                SetVec4(capture.constants, 0, dt, m_softening * m_softening, 1.0f, static_cast<float>(m_count));
                SetVec4(capture.constants, 1, static_cast<float>(m_blackHoleIndex[0]), static_cast<float>(m_blackHoleIndex[1]),
                    4.0f / std::max(settings.speedOfLight, 1e-6f), 0); // J_kritik / M = 4G/c (G = 1)
                capture.groupsX = 2; // kara delik başına bir iş grubu
                m_renderer->Dispatch(capture);
            }
            else if (settings.blackHoleSinks)
            {
                // Adım sonunda konum ve hızlar eşzamanlı: yutma, ardından kara delik birleşmesi.
                ComputeDispatch accrete;
                accrete.shader = m_accreteShader;
                accrete.writeBuffers[0] = m_positions;
                accrete.writeBuffers[1] = m_velocities;
                SetVec4(accrete.constants, 0, settings.accretionRadius, m_softening * m_softening, 1.0f, static_cast<float>(m_count));
                SetVec4(accrete.constants, 1, static_cast<float>(m_blackHoleIndex[0]), static_cast<float>(m_blackHoleIndex[1]), 0, 0);
                accrete.groupsX = 2; // kara delik başına bir iş grubu
                m_renderer->Dispatch(accrete);

                ComputeDispatch merge = accrete;
                merge.shader = m_mergeShader;
                SetVec4(merge.constants, 0, settings.mergeRadius, m_softening * m_softening, 1.0f, static_cast<float>(m_count));
                merge.groupsX = 1;
                m_renderer->Dispatch(merge);
            }

            m_time += dt;
            ++m_steps;
        }
    }

    void NBodySimulation::RequestBlackHoleInfo()
    {
        if (!IsReady()) return;
        for (uint32_t t : m_infoTickets) if (t != 0) return; // önceki okuma sürüyor
        for (int i = 0; i < 2; ++i)
        {
            m_infoTickets[2 * i] = m_renderer->BeginReadback(m_positions, m_blackHoleIndex[i], 1);
            m_infoTickets[2 * i + 1] = m_renderer->BeginReadback(m_velocities, m_blackHoleIndex[i], 1);
        }
        m_infoRequestTime = m_time;
        m_infoStale = false;
    }

    void NBodySimulation::PollBlackHoleInfo()
    {
        if (!IsReady()) return;
        bool pending = false, any = false;
        for (int k = 0; k < 4; ++k)
        {
            if (m_infoTickets[k] == 0) continue;
            any = true;
            if (m_renderer->TryCompleteReadback(m_infoTickets[k], m_infoData[k])) m_infoTickets[k] = 0;
            else pending = true;
        }
        if (!any || pending) return;
        if (m_infoStale) { m_infoStale = false; return; }
        for (int i = 0; i < 2; ++i)
        {
            const float* p = m_infoData[2 * i];
            const float* v = m_infoData[2 * i + 1];
            BlackHoleState& b = m_blackHoles[i];
            b.position[0] = p[0]; b.position[1] = p[1]; b.position[2] = p[2];
            b.velocity[0] = v[0]; b.velocity[1] = v[1]; b.velocity[2] = v[2];
            b.mass = p[3];
            b.alive = p[3] > 0.0f;
        }
        if (m_mergeTime < 0.0 && (!m_blackHoles[0].alive || !m_blackHoles[1].alive))
        {
            m_mergeTime = m_infoRequestTime; // okuma aralığı kadar gecikmeyle gözlenir
        }
    }

    void NBodySimulation::RequestGalaxyCenters()
    {
        if (!IsReady() || m_centerTickets[0] != 0 || m_centerTickets[1] != 0) return;
        m_centerTickets[0] = m_renderer->BeginReadback(m_positions, 0, m_count);
        m_centerTickets[1] = m_renderer->BeginReadback(m_velocities, 0, m_count);
        m_centerRequestTime = m_time;
        m_centerStale = false;
    }

    void NBodySimulation::PollGalaxyCenters()
    {
        if (!IsReady() || (m_centerTickets[0] == 0 && m_centerTickets[1] == 0)) return;
        static std::vector<Float4> pos, vel;
        pos.resize(m_count);
        vel.resize(m_count);
        if (m_centerTickets[0] != 0 && m_renderer->TryCompleteReadback(m_centerTickets[0], pos.data())) m_centerTickets[0] = 0;
        if (m_centerTickets[1] != 0 && m_renderer->TryCompleteReadback(m_centerTickets[1], vel.data())) m_centerTickets[1] = 0;
        if (m_centerTickets[0] != 0 || m_centerTickets[1] != 0) return;
        if (m_centerStale) { m_centerStale = false; return; }

        // Daralan küre: ışıklı (yıldız) parçacıkların kütle merkezinden başla; her adımda yarıçapı %2,5 küçült ve
        // içerideki parçacıkların kütle merkezini yeniden al; küredeki parçacık sayısı başlangıcın %5'ine (en az 64)
        // inince dur (Power ve ark. 2003, §2.5). Karanlık madde, kara delik ve yutulmuş parçacıklar dışarıda bırakılır.
        std::vector<uint32_t> members;
        for (int g = 0; g < 3; ++g)
        {
            members.clear();
            for (uint32_t i = 0; i < m_count; ++i)
            {
                const uint32_t tag = static_cast<uint32_t>(vel[i].w + 0.5f);
                if ((tag & (TagBlackHole | 8u | TagHalo)) != 0 || pos[i].w <= 0.0f) continue;
                const int id = (tag & TagThirdGalaxy) ? 2 : ((tag & TagSecondGalaxy) ? 1 : 0);
                if (id == g) members.push_back(i);
            }
            GalaxyCenter& c = m_centers[g];
            c = {};
            if (members.size() < 64) continue;
            auto centerOf = [&](const V3& at, double r2, V3& com, V3& cov, uint32_t& n) {
                double m = 0.0;
                com = {}; cov = {}; n = 0;
                for (uint32_t i : members)
                {
                    const V3 p{ pos[i].x, pos[i].y, pos[i].z };
                    const V3 d = p - at;
                    if (Dot(d, d) > r2) continue;
                    com = com + p * pos[i].w;
                    cov = cov + V3{ vel[i].x, vel[i].y, vel[i].z } * pos[i].w;
                    m += pos[i].w;
                    ++n;
                }
                if (m > 0.0) { com = com * (1.0 / m); cov = cov * (1.0 / m); }
            };
            V3 center, velocity;
            uint32_t n = 0;
            centerOf(V3{}, 1e30, center, velocity, n);
            double r = 0.0;
            for (uint32_t i : members)
            {
                const V3 d = V3{ pos[i].x, pos[i].y, pos[i].z } - center;
                r = std::max(r, std::sqrt(Dot(d, d)));
            }
            const uint32_t stopAt = std::max<uint32_t>(64, static_cast<uint32_t>(members.size() / 20));
            for (int it = 0; it < 2000 && n > stopAt; ++it)
            {
                r *= 0.975;
                V3 nc, nv;
                uint32_t nn = 0;
                centerOf(center, r * r, nc, nv, nn);
                if (nn < stopAt) break;
                center = nc; velocity = nv; n = nn;
            }
            c.position[0] = float(center.x); c.position[1] = float(center.y); c.position[2] = float(center.z);
            c.velocity[0] = float(velocity.x); c.velocity[1] = float(velocity.y); c.velocity[2] = float(velocity.z);
            c.particles = n;
            c.valid = true;
        }
        m_centerTime = m_centerRequestTime;
    }

    void NBodySimulation::UpdateBlackHoleInfo()
    {
        if (m_centerTickets[0] != 0 || m_centerTickets[1] != 0) m_centerStale = true;
        for (GalaxyCenter& c : m_centers) c = {};
        if (!IsReady()) return;
        for (uint32_t t : m_infoTickets) if (t != 0) { m_infoStale = true; break; } // bekleyen okuma artık eski
        for (int i = 0; i < 2; ++i)
        {
            Float4 p{}, v{};
            m_renderer->ReadGpuBuffer(m_positions, m_blackHoleIndex[i], 1, &p);
            m_renderer->ReadGpuBuffer(m_velocities, m_blackHoleIndex[i], 1, &v);
            BlackHoleState& b = m_blackHoles[i];
            b.position[0] = p.x; b.position[1] = p.y; b.position[2] = p.z;
            b.velocity[0] = v.x; b.velocity[1] = v.y; b.velocity[2] = v.z;
            b.mass = p.w;
            b.alive = p.w > 0.0f;
        }
        if (m_mergeTime < 0.0 && (!m_blackHoles[0].alive || !m_blackHoles[1].alive))
        {
            m_mergeTime = m_time; // okuma aralığı kadar gecikmeyle gözlenir
        }
    }

    NBodySnapshot NBodySimulation::Capture()
    {
        NBodySnapshot s;
        if (!IsReady()) return s;
        s.count = m_count;
        s.positions.resize(size_t(m_count) * 4);
        s.velocities.resize(size_t(m_count) * 4);
        s.accelerations.resize(size_t(m_count) * 4);
        m_renderer->ReadGpuBuffer(m_positions, 0, m_count, s.positions.data());
        m_renderer->ReadGpuBuffer(m_velocities, 0, m_count, s.velocities.data());
        m_renderer->ReadGpuBuffer(m_accelerations, 0, m_count, s.accelerations.data());
        s.blackHoleIndex[0] = m_blackHoleIndex[0];
        s.blackHoleIndex[1] = m_blackHoleIndex[1];
        s.initialBlackHoleMass[0] = m_blackHoles[0].initialMass;
        s.initialBlackHoleMass[1] = m_blackHoles[1].initialMass;
        s.time = m_time;
        s.steps = m_steps;
        s.mergeTime = m_mergeTime;
        s.softening = m_softening;
        s.sceneRadius = m_sceneRadius;
        s.bulgeParticleMass[0] = m_bulgeParticleMass[0];
        s.bulgeParticleMass[1] = m_bulgeParticleMass[1];
        return s;
    }

    void NBodySimulation::Restore(const NBodySnapshot& s)
    {
        if (!s.IsValid()) return;
        CreateBuffers(s.positions.data(), s.velocities.data(), s.accelerations.data(), s.count);
        m_blackHoleIndex[0] = s.blackHoleIndex[0];
        m_blackHoleIndex[1] = s.blackHoleIndex[1];
        m_blackHoles[0].initialMass = s.initialBlackHoleMass[0];
        m_blackHoles[1].initialMass = s.initialBlackHoleMass[1];
        m_time = s.time;
        m_steps = s.steps;
        m_mergeTime = s.mergeTime;
        m_softening = s.softening;
        m_sceneRadius = s.sceneRadius;
        m_bulgeParticleMass[0] = s.bulgeParticleMass[0];
        m_bulgeParticleMass[1] = s.bulgeParticleMass[1];
        UpdateBlackHoleInfo();
    }

    void NBodySimulation::Draw(const float* viewProjection, uint32_t viewportWidth, uint32_t viewportHeight, const NBodyRenderSettings& settings)
    {
        if (!IsReady()) return;
        ProceduralDraw draw;
        draw.shader = m_drawShader;
        draw.buffers[0] = m_positions;
        draw.buffers[1] = m_velocities;
        std::copy(viewProjection, viewProjection + 16, draw.constants.data.begin());
        // Toplam ışık parçacık sayısından bağımsız kalsın: parlaklık 8192 parçacığa göre ölçeklenir.
        const float brightness = settings.brightness * 8192.0f / static_cast<float>(m_count);
        SetVec4(draw.constants, 4, settings.starSizePx, brightness, static_cast<float>(std::max(1u, viewportWidth)), static_cast<float>(std::max(1u, viewportHeight)));
        SetVec4(draw.constants, 5, SrgbToLinear(settings.colorA[0]), SrgbToLinear(settings.colorA[1]), SrgbToLinear(settings.colorA[2]),
            settings.colorMode == StarColorMode::BySpeed ? 1.0f : 0.0f);
        SetVec4(draw.constants, 6, SrgbToLinear(settings.colorB[0]), SrgbToLinear(settings.colorB[1]), SrgbToLinear(settings.colorB[2]),
            std::max(settings.speedScale, 1e-3f));
        SetVec4(draw.constants, 9, 0.0f, 0, 0, 0);
        SetVec4(draw.constants, 10, settings.showDarkMatter ? 1.0f : 0.0f, settings.darkMatterBrightness, 0, 0);
        SetVec4(draw.constants, 11, SrgbToLinear(settings.colorC[0]), SrgbToLinear(settings.colorC[1]), SrgbToLinear(settings.colorC[2]), 0);
        draw.state = { DepthMode::Disabled, BlendMode::Additive, false };
        draw.topology = PrimitiveTopology::Triangles;
        draw.vertexCount = m_count * 6;
        m_renderer->DrawProcedural(draw);
    }

    void NBodySimulation::DrawMarkers(const float* viewProjection, uint32_t viewportWidth, uint32_t viewportHeight, const NBodyRenderSettings& settings)
    {
        if (!IsReady() || !settings.showBlackHoleMarkers) return;
        // İşaretçi bir arayüz öğesidir (sahne ışığı değil): ton eşlemeden sonra doğrudan ekran hedefine çizilir,
        // böylece bulge çekirdeğinin bloom'u halkayı örtmez. Renk ekran (sRGB) değeridir.
        ProceduralDraw draw;
        draw.shader = m_drawShader;
        draw.buffers[0] = m_positions;
        draw.buffers[1] = m_velocities;
        std::copy(viewProjection, viewProjection + 16, draw.constants.data.begin());
        SetVec4(draw.constants, 4, 0.0f, 0.0f, static_cast<float>(std::max(1u, viewportWidth)), static_cast<float>(std::max(1u, viewportHeight)));
        SetVec4(draw.constants, 7, 1.0f, settings.markerSizePx, 0, 0);
        SetVec4(draw.constants, 8, 1.0f, 0.35f, 0.9f, 0);
        SetVec4(draw.constants, 9, 1.0f, static_cast<float>(m_blackHoleIndex[0]), static_cast<float>(m_blackHoleIndex[1]), 0);
        draw.state = { DepthMode::Disabled, BlendMode::Alpha, false };
        draw.topology = PrimitiveTopology::Triangles;
        draw.vertexCount = 2 * 6;
        m_renderer->DrawProcedural(draw);
    }
}

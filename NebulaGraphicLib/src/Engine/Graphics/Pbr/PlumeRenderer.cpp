#include "PlumeRenderer.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace Nebula::Pbr
{
    namespace
    {
        // Çizim sabitleri: d0 = (çıkış, L_c), d1 = (eksen, r_e), d2 = (taban u, r_j), d3 = (taban v, L_s),
        // d4 = (kutu yarıçapı R, kutu boyu X, karışma açılımı, elmas çarpanı), d5 = (S, κ₀), d6 = (elmas ışıması, 0).
        // Ortak ışın yürütme (HLSL ve GLSL aynı metin; D(i), F(i) ve tür adları önsözde tanımlanır).
        const char* MarchSource = R"src(
float PlumeNoise(float2 p)   // ayrık gradyan gürültüsü (Jimenez 2014): adım bantlaşmasını kırar
{
    return frac(52.9829189 * frac(dot(p, float2(0.06711056, 0.00583715))));
}
float4 PlumeMarch(float3 world, float3 normal, float2 pixel)
{
    float3 cam = F(8).xyz;
    float3 rd = world - cam;
    float tBack = length(rd);
    rd /= max(tBack, 1e-6);
    if (dot(normal, rd) <= 0.0) return float4(0.0, 0.0, 0.0, -1.0);   // yalnız arka yüzler (kamera kutunun içindeyken de)
    float3 ax = D(1).xyz, eu = D(2).xyz, ev = D(3).xyz;
    float3 o = cam - D(0).xyz;
    float3 lo = float3(dot(o, eu), dot(o, ax), dot(o, ev));
    float3 ld = float3(dot(rd, eu), dot(rd, ax), dot(rd, ev));
    float R = D(4).x, X = D(4).y;
    float3 sgn = step(float3(0.0, 0.0, 0.0), ld) * 2.0 - 1.0;
    float3 inv = 1.0 / (max(abs(ld), float3(1e-8, 1e-8, 1e-8)) * sgn);
    float3 ta = (float3(-R, 0.0, -R) - lo) * inv, tb = (float3(R, X, R) - lo) * inv;
    float3 tn = min(ta, tb);
    float t0 = max(max(max(tn.x, tn.y), tn.z), 0.0);
    float t1 = tBack;
    if (F(15).z > 0.5)
    {
        float4 wv = float4(F(0).w, F(1).w, F(2).w, F(3).w);
        float w0 = dot(float4(cam, 1.0), wv), wd = dot(float4(rd, 0.0), wv);
        if (wd > 1e-8) { t0 = max(t0, (F(15).x - w0) / wd); t1 = min(t1, (F(15).y - w0) / wd); }
    }
    float Lc = D(0).w, re = D(1).w, rj = D(2).w, Ls = D(3).w, spread = D(4).z, A = D(4).w;
    // Jetin sınır konisi, yarıçap 1,5 (max(r_e, r_j) + yayılma x) >= 1,5 r(x): dışında yoğunluk e^(-4,5)'in altındadır. Işın aralığı
    // koni kesişimiyle daraltılır (Real-Time Rendering 4. bs. §22.7); boş kutuda adım atılmaz.
    float q0 = 1.5 * (max(re, rj) + spread * lo.y), q1 = 1.5 * spread * ld.y;
    float qa = dot(ld.xz, ld.xz) - q1 * q1, qb = dot(lo.xz, ld.xz) - q0 * q1, qc = dot(lo.xz, lo.xz) - q0 * q0;
    if (qa > 1e-5)
    {
        float disc = qb * qb - qa * qc;
        if (disc <= 0.0) return float4(0.0, 0.0, 0.0, -1.0);
        float root = sqrt(disc);
        t0 = max(t0, (-qb - root) / qa);
        t1 = min(t1, (-qb + root) / qa);
    }
    if (t1 <= t0) return float4(0.0, 0.0, 0.0, -1.0);
    float3 S = D(5).xyz;
    float k0 = D(5).w;
    float3 Jd = D(6).xyz;
    float adjust = max(Ls, re);
    // Mach diski olmayan jette yoğunluk pürüzsüzdür (Gauss kesit): 28 adım yeter; diskler ince olduğu için 96.
    int N = A > 0.0 && Ls > 0.0 ? 96 : 28;
    float dt = (t1 - t0) / float(N);
    float jit = PlumeNoise(pixel);
    float3 L = float3(0.0, 0.0, 0.0);
    float T = 1.0;
    for (int k = 0; k < N; ++k)
    {
        float3 p = lo + ld * (t0 + (float(k) + jit) * dt);
        float x = max(p.y, 0.0);
        float r = rj + (re - rj) * exp(-x / adjust) + spread * x;
        float q = dot(p.xz, p.xz) / (r * r);
        float fall = (re * re) / (r * r) * exp(-x / Lc);
        float a = 1.0 - exp(-k0 * fall * exp(-2.0 * q) * dt);
        float3 e = S * a;
        if (A > 0.0 && Ls > 0.0)
        {
            float ph = frac(x / Ls + 0.5) - 0.5;
            float dia = A * exp(-x / (4.0 * Ls)) * exp(-24.0 * ph * ph) * exp(-3.0 * q) * smoothstep(0.5 * Ls, 0.8 * Ls, x);
            e += Jd * (dia * fall * dt);
        }
        L += T * e;
        T *= 1.0 - a;
        if (T < 1e-3) break;
    }
    return float4(L, 1.0 - T);
}
)src";

        const char* VertexHLSL = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
cbuffer FrameData : register(b1) { float4 f[64]; };
struct VSInput { float3 P : POSITION; float3 N : NORMAL; };
struct VSOutput { float4 Position : SV_POSITION; float3 World : TEXCOORD0; float3 Normal : TEXCOORD1; };
VSOutput VSMain(VSInput i)
{
    float3 ax = d[1].xyz, eu = d[2].xyz, ev = d[3].xyz;
    float R = d[4].x, X = d[4].y;
    float3 w = d[0].xyz + ax * ((i.P.y * 0.5f + 0.5f) * X) + eu * (i.P.x * R) + ev * (i.P.z * R);
    VSOutput o;
    o.Position = mul(float4(w, 1.0f), float4x4(f[0], f[1], f[2], f[3]));
    if (o.Position.w > 0.0f) o.Position.z = clamp(o.Position.z, 0.0f, o.Position.w * 0.99999f);   // derinlik sıkıştırma
    o.World = w;
    o.Normal = eu * i.N.x + ax * i.N.y + ev * i.N.z;
    return o;
}
)hlsl";
        const char* PixelHLSLHead = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
cbuffer FrameData : register(b1) { float4 f[64]; };
Texture2D ExposureTex : register(t10);
struct VSOutput { float4 Position : SV_POSITION; float3 World : TEXCOORD0; float3 Normal : TEXCOORD1; };
#define D(i) d[i]
#define F(i) f[i]
)hlsl";
        const char* PixelHLSLMain = R"hlsl(
float4 PSMain(VSOutput input) : SV_TARGET
{
    float4 r = PlumeMarch(input.World, normalize(input.Normal), input.Position.xy);
    if (r.w < 0.0f) discard;
    float3 color = r.rgb;
    if (f[45].x > 0.5f) color *= exp2(ExposureTex.Load(int3(0, 0, 0)).r);
    return float4(min(color, 6.0e4f), r.w);
}
)hlsl";

        const char* VertexGLSL = R"glsl(#version 330 core
layout(location = 0) in vec3 a_P;
layout(location = 1) in vec3 a_N;
uniform vec4 u_Data[16];
uniform vec4 u_Frame[64];
out vec3 v_World; out vec3 v_Normal;
void main()
{
    vec3 ax = u_Data[1].xyz, eu = u_Data[2].xyz, ev = u_Data[3].xyz;
    float R = u_Data[4].x, X = u_Data[4].y;
    vec3 w = u_Data[0].xyz + ax * ((a_P.y * 0.5 + 0.5) * X) + eu * (a_P.x * R) + ev * (a_P.z * R);
    gl_Position = mat4(u_Frame[0], u_Frame[1], u_Frame[2], u_Frame[3]) * vec4(w, 1.0);
    if (gl_Position.w > 0.0) gl_Position.z = clamp(gl_Position.z, -gl_Position.w, gl_Position.w * 0.99999);
    v_World = w;
    v_Normal = eu * a_N.x + ax * a_N.y + ev * a_N.z;
}
)glsl";
        const char* FragmentGLSLHead = R"glsl(#version 330 core
in vec3 v_World; in vec3 v_Normal;
out vec4 o_Color;
uniform vec4 u_Data[16];
uniform vec4 u_Frame[64];
uniform sampler2D u_Exposure;
#define float2 vec2
#define float3 vec3
#define float4 vec4
#define frac fract
#define D(i) u_Data[i]
#define F(i) u_Frame[i]
)glsl";
        const char* FragmentGLSLMain = R"glsl(
void main()
{
    vec4 r = PlumeMarch(v_World, normalize(v_Normal), gl_FragCoord.xy);
    if (r.w < 0.0) discard;
    vec3 color = r.rgb;
    if (u_Frame[45].x > 0.5) color *= exp2(texelFetch(u_Exposure, ivec2(0, 0), 0).r);
    o_Color = vec4(min(color, vec3(6.0e4)), r.w);
}
)glsl";

        void Cross(const float a[3], const float b[3], float o[3])
        {
            o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
        }
        void Normalize(float v[3])
        {
            const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (l > 0.0f) for (int k = 0; k < 3; ++k) v[k] /= l;
        }
    }

    void PlumeRenderer::Initialize(Renderer& renderer)
    {
        const bool d3d = renderer.GetBackendType() == BackendType::DirectX11;
        ShaderDescription s;
        if (d3d) s = { ShaderLanguage::HLSL, VertexHLSL, std::string(PixelHLSLHead) + MarchSource + PixelHLSLMain, "Rocket Plume" };
        else s = { ShaderLanguage::GLSL, VertexGLSL, std::string(FragmentGLSLHead) + MarchSource + FragmentGLSLMain, "Rocket Plume" };
        s.inputLayout = { { VertexAttributeSemantic::Position, 0, 0, 3 }, { VertexAttributeSemantic::Normal, 1, 12, 3 } };
        m_material = renderer.CreateMaterial(renderer.CreateShader(s));

        // Birim küp [−1, 1]³, yüz başına dış normal (sarım yönü önemsiz: arka yüz shader'da normalden seçilir).
        MeshDescription m;
        m.topology = PrimitiveTopology::Triangles;
        m.vertexStrideBytes = 6 * sizeof(float);
        m.layout = s.inputLayout;
        for (int axis = 0; axis < 3; ++axis)
            for (int side = -1; side <= 1; side += 2)
            {
                const int a = (axis + 1) % 3, b = (axis + 2) % 3;
                const uint32_t base = uint32_t(m.vertices.size() / 6);
                static const float corners[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
                for (const auto& c : corners)
                {
                    float p[3], n[3] = { 0, 0, 0 };
                    p[axis] = float(side); p[a] = c[0]; p[b] = c[1];
                    n[axis] = float(side);
                    m.vertices.insert(m.vertices.end(), { p[0], p[1], p[2], n[0], n[1], n[2] });
                }
                m.indices.insert(m.indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
            }
        m_box = renderer.CreateMesh(m);
    }

    void PlumeRenderer::Shutdown()
    {
        m_material.reset();
        m_box.reset();
    }

    void PlumeRenderer::Submit(Renderer& renderer, const std::vector<PlumeInstance>& plumes)
    {
        if (!m_material || !m_box) return;
        constexpr float SqrtHalfPi = 1.2533141f;   // ∫ e^{−2ρ²/r²} dρ (−∞, ∞) = r √(π/2)
        for (const PlumeInstance& p : plumes)
        {
            float ax[3] = { p.axis[0], p.axis[1], p.axis[2] };
            Normalize(ax);
            const float ref[3] = { std::fabs(ax[0]) < 0.9f ? 1.0f : 0.0f, std::fabs(ax[0]) < 0.9f ? 0.0f : 1.0f, 0.0f };
            float u[3], v[3];
            Cross(ax, ref, u); Normalize(u);
            Cross(ax, u, v);
            const float length = 3.0f * p.coreLength + 2.0f * p.cellSpacing;
            const float radius = 1.5f * std::max(p.exitRadius, p.jetRadius + p.spread * length);
            const float k0 = std::max(p.opticalDepth, 1e-4f) / (p.exitRadius * SqrtHalfPi);

            DrawCommand c;
            c.mesh = m_box;
            c.material = m_material;
            c.state = { DepthMode::TestOnly, BlendMode::Premultiplied, false, CullMode::None };
            float* d = c.constants.data.data();
            auto set = [&](int slot, float x, float y, float z, float w) { d[slot * 4] = x; d[slot * 4 + 1] = y; d[slot * 4 + 2] = z; d[slot * 4 + 3] = w; };
            set(0, p.exit[0], p.exit[1], p.exit[2], std::max(p.coreLength, 1e-3f));
            set(1, ax[0], ax[1], ax[2], p.exitRadius);
            set(2, u[0], u[1], u[2], p.jetRadius);
            set(3, v[0], v[1], v[2], p.cellSpacing);
            set(4, radius, length, p.spread, p.diamonds);
            set(5, p.source[0], p.source[1], p.source[2], k0);
            set(6, p.diamondEmission[0], p.diamondEmission[1], p.diamondEmission[2], 0.0f);
            renderer.Submit(std::move(c));
        }
    }
}

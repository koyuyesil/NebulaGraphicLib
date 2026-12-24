#include "EnergyEffectRenderer.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace Nebula::Pbr
{
    namespace
    {
        // Çizim sabitleri: d0 = (merkez ya da A ucu, tür), d1 = (yarıçap, yaş 0–1, tohum, saniye), d2 = (renk × ışıklılık, 0),
        // d3 = (vuruş yönü, 0), d4 = (dörtgen merkezi ya da B ucu, 0), d5 = (u ekseni, A genişliği), d6 = (v ekseni, B genişliği).
        const char* ShadeSource = R"src(
float EHash(float3 p)
{
    p = frac(p * 0.3183099 + float3(0.1, 0.17, 0.13));
    p *= 17.0;
    return frac(p.x * p.y * p.z * (p.x + p.y + p.z));
}
float ENoise(float3 x)
{
    float3 i = floor(x), f = frac(x);
    f = f * f * (3.0 - 2.0 * f);
    float a = lerp(lerp(EHash(i), EHash(i + float3(1.0, 0.0, 0.0)), f.x), lerp(EHash(i + float3(0.0, 1.0, 0.0)), EHash(i + float3(1.0, 1.0, 0.0)), f.x), f.y);
    float b = lerp(lerp(EHash(i + float3(0.0, 0.0, 1.0)), EHash(i + float3(1.0, 0.0, 1.0)), f.x), lerp(EHash(i + float3(0.0, 1.0, 1.0)), EHash(i + float3(1.0, 1.0, 1.0)), f.x), f.y);
    return lerp(a, b, f.z);
}
float EFbm(float3 p) { return 0.55 * ENoise(p) + 0.29 * ENoise(p * 2.03 + 7.1) + 0.16 * ENoise(p * 4.11 + 3.7); }
float EHexEdge(float2 p)   // altıgen döşemede hücre kenarına yakınlık [0, 1]
{
    float2 s = float2(1.0, 1.7320508);
    float2 a = p - s * floor(p / s) - 0.5 * s;
    float2 q = p + 0.5 * s;
    float2 b = q - s * floor(q / s) - 0.5 * s;
    float2 g = dot(a, a) < dot(b, b) ? a : b;
    g = abs(g);
    float d = max(g.x, dot(g, float2(0.5, 0.8660254)));   // kenarda 0,5
    return smoothstep(0.40, 0.49, d);
}
float EShell(float3 n, float3 rd, float mode, float age, float seed, float3 hitDir, float time)
{
    float ndv = abs(dot(n, rd));
    if (mode < 1.5)
    {
        float3 an = abs(n);
        float2 uv = an.x > an.y && an.x > an.z ? n.yz : (an.y > an.z ? n.xz : n.xy);
        float hex = EHexEdge(uv * 7.0);
        float ang = acos(clamp(dot(n, hitDir), -1.0, 1.0));
        float ring = exp(-pow((ang - seed * 2.4) * 5.0, 2.0)) * (1.0 - seed);
        float spot = exp(-ang * ang * 7.0) * (1.0 - seed);
        float fres = pow(1.0 - ndv, 5.0);
        float pulse = 0.85 + 0.15 * sin(time * 9.0 + n.y * 14.0);
        return pulse * (0.55 * fres + hex * (0.10 + 0.9 * ring + 0.8 * spot) + 0.35 * ring + 0.5 * spot);
    }
    float rim = min(0.10 / max(ndv, 0.04), 2.2);
    float wisps = 0.55 + 0.9 * EFbm(n * 5.0 + seed * 9.0 + age * 2.0);
    return rim * wisps * pow(1.0 - age, 1.6);
}
float4 EnergyShade(float3 world, float2 uv, float viewDepth, float2 pixel)
{
    if (F(15).z > 0.5 && (viewDepth < F(15).x || viewDepth >= F(15).y)) return float4(0.0, 0.0, 0.0, -1.0);
    float mode = D(0).w, R = D(1).x, age = D(1).y, seed = D(1).z, time = D(1).w;
    float3 L = D(2).xyz;
    if (mode < 0.5)
    {
        float core = exp(-uv.x * uv.x * 14.0), halo = 0.22 * exp(-uv.x * uv.x * 3.0) * (1.0 - uv.x * uv.x);
        float fade = pow(1.0 - age, 2.0);
        float3 c = L * (core + halo) + float3(1.0, 1.0, 1.0) * max(L.x, max(L.y, L.z)) * 0.6 * exp(-uv.x * uv.x * 60.0);
        return float4(c * fade, 0.0);
    }
    float3 cam = F(8).xyz, rd = normalize(world - cam), oc = cam - D(0).xyz;
    float b = dot(oc, rd), disc = b * b - dot(oc, oc) + R * R;
    if (disc <= 0.0) return float4(0.0, 0.0, 0.0, -1.0);
    float h = sqrt(disc), t0 = -b - h, t1 = -b + h;
    float cosv = max(dot(rd, D(8).xyz), 1e-4), s0 = D(7).x / cosv, s1 = D(7).y / cosv;   // dilimin ışın üzerindeki aralığı
    if (t1 <= s0 || t0 >= s1) return float4(0.0, 0.0, 0.0, -1.0);
    if (mode < 2.5)
    {
        float s = 0.0;
        if (t0 > s0 && t0 <= s1) s += EShell((oc + rd * t0) / R, rd, mode, age, seed, D(3).xyz, time);
        if (t1 > s0 && t1 <= s1) s += 0.5 * EShell((oc + rd * t1) / R, rd, mode, age, seed, D(3).xyz, time);
        if (mode > 1.5 && t0 <= 0.0) s *= 0.4;   // dalganın içinden bakış: bütün ekranı boyamasın
        float glow = mode < 1.5 ? 0.0 : 0.05 * pow(1.0 - age, 3.0) * D(7).z;
        return float4(L * (s + glow), 0.0);
    }
    t0 = max(t0, s0);
    t1 = min(t1, s1);
    const int N = 4;   // dilim başına adım
    float dt = (t1 - t0) / float(N);
    float jit = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
    float3 sum = float3(0.0, 0.0, 0.0);
    float T = 1.0;
    float cool = pow(1.0 - age, 1.4);
    for (int k = 0; k < N; ++k)
    {
        float3 p = (oc + rd * (t0 + (float(k) + jit) * dt)) / R;
        float r = length(p);
        float n = EFbm(p * 2.6 + float3(seed, seed * 1.7, -age * 1.6));
        float dens = clamp((1.05 - r - 0.9 * (1.0 - n) * (0.35 + 0.8 * age)) * 3.0, 0.0, 1.0);
        if (dens <= 0.001) continue;
        float heat = clamp(cool * (1.35 - r) * (0.45 + 1.1 * n), 0.0, 1.0);
        float a = 1.0 - exp(-dens * (1.0 - 0.55 * age) * 5.0 * dt / R);
        float3 hot = lerp(L, float3(1.0, 0.92, 0.78) * max(L.x, max(L.y, L.z)), heat * heat);
        sum += T * a * hot * (heat * heat * heat * 1.5);
        T *= 1.0 - a;
        if (T < 0.02) break;
    }
    float out01 = smoothstep(1.0, 0.75, age);
    return float4(sum * out01, (1.0 - T) * 0.85 * out01);
}
)src";
        const char* VertexBody = R"src(
    float3 cam = F(8).xyz;
    float3 w = D(4).xyz + D(5).xyz * P.x + D(6).xyz * P.y;
    if (D(0).w < 0.5)
    {
        float3 A = D(0).xyz, B = D(4).xyz;
        float s = P.y * 0.5 + 0.5;
        float3 c = lerp(A, B, s);
        float3 side = cross(B - A, c - cam);
        float sl = length(side);
        side = sl > 1e-6 ? side / sl : float3(1.0, 0.0, 0.0);
        w = c + side * (P.x * lerp(D(5).w, D(6).w, s));
    }
)src";
        std::string VertexHLSL()
        {
            return std::string(R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
cbuffer FrameData : register(b1) { float4 f[64]; };
#define D(i) d[i]
#define F(i) f[i]
struct VSOutput { float4 Position : SV_POSITION; float3 World : TEXCOORD0; float3 Uv : TEXCOORD1; };
VSOutput VSMain(float3 P : POSITION)
{
)hlsl") + VertexBody + R"hlsl(
    VSOutput o;
    o.Position = mul(float4(w, 1.0f), float4x4(f[0], f[1], f[2], f[3]));
    o.World = w;
    o.Uv = float3(P.xy, o.Position.w);
    if (o.Position.w > 0.0f) o.Position.z = clamp(o.Position.z, 0.0f, o.Position.w * 0.99999f);
    return o;
}
)hlsl";
        }
        std::string PixelHLSL()
        {
            return std::string(R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
cbuffer FrameData : register(b1) { float4 f[64]; };
Texture2D ExposureTex : register(t10);
struct VSOutput { float4 Position : SV_POSITION; float3 World : TEXCOORD0; float3 Uv : TEXCOORD1; };
#define D(i) d[i]
#define F(i) f[i]
)hlsl") + ShadeSource + R"hlsl(
float4 PSMain(VSOutput input) : SV_TARGET
{
    float4 r = EnergyShade(input.World, input.Uv.xy, input.Uv.z, input.Position.xy);
    if (r.w < 0.0f) discard;
    float3 color = r.rgb;
    if (f[45].x > 0.5f) color *= exp2(ExposureTex.Load(int3(0, 0, 0)).r);
    return float4(min(color, 6.0e4f), r.w);
}
)hlsl";
        }
        const char* GlslDefines = R"glsl(
#define float2 vec2
#define float3 vec3
#define float4 vec4
#define frac fract
#define lerp mix
#define D(i) u_Data[i]
#define F(i) u_Frame[i]
uniform vec4 u_Data[16];
uniform vec4 u_Frame[64];
)glsl";
        std::string VertexGLSL()
        {
            return std::string("#version 330 core\nlayout(location = 0) in vec3 P;\nout vec3 v_World; out vec3 v_Uv;\n") + GlslDefines + "void main()\n{\n" + VertexBody + R"glsl(
    gl_Position = mat4(u_Frame[0], u_Frame[1], u_Frame[2], u_Frame[3]) * vec4(w, 1.0);
    v_World = w;
    v_Uv = vec3(P.xy, gl_Position.w);
    if (gl_Position.w > 0.0) gl_Position.z = clamp(gl_Position.z, -gl_Position.w, gl_Position.w * 0.99999);
}
)glsl";
        }
        std::string FragmentGLSL()
        {
            return std::string("#version 330 core\nin vec3 v_World; in vec3 v_Uv;\nout vec4 o_Color;\nuniform sampler2D u_Exposure;\n") + GlslDefines + ShadeSource + R"glsl(
void main()
{
    vec4 r = EnergyShade(v_World, v_Uv.xy, v_Uv.z, gl_FragCoord.xy);
    if (r.w < 0.0) discard;
    vec3 color = r.rgb;
    if (u_Frame[45].x > 0.5) color *= exp2(texelFetch(u_Exposure, ivec2(0, 0), 0).r);
    o_Color = vec4(min(color, vec3(6.0e4)), r.w);
}
)glsl";
        }
        float Len(const float v[3]) { return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); }
        void Cross(const float a[3], const float b[3], float o[3])
        {
            o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
        }
    }

    void EnergyEffectRenderer::Initialize(Renderer& renderer)
    {
        ShaderDescription s;
        if (renderer.GetBackendType() == BackendType::DirectX11) s = { ShaderLanguage::HLSL, VertexHLSL(), PixelHLSL(), "Energy Effect" };
        else s = { ShaderLanguage::GLSL, VertexGLSL(), FragmentGLSL(), "Energy Effect" };
        s.inputLayout = { { VertexAttributeSemantic::Position, 0, 0, 3 } };
        m_material = renderer.CreateMaterial(renderer.CreateShader(s));
        MeshDescription m;
        m.topology = PrimitiveTopology::Triangles;
        m.vertexStrideBytes = 3 * sizeof(float);
        m.layout = s.inputLayout;
        m.vertices = { -1, -1, 0, 1, -1, 0, 1, 1, 0, -1, 1, 0 };
        m.indices = { 0, 1, 2, 0, 2, 3 };
        m_quad = renderer.CreateMesh(m);
    }

    void EnergyEffectRenderer::Shutdown()
    {
        m_material.reset();
        m_quad.reset();
    }

    void EnergyEffectRenderer::Submit(Renderer& renderer, const EnergyEffects* effects, const double origin[3], const float camera[3],
        const float vp[16], float viewportHeight, float luminanceScale, float depthNear, float depthFar)
    {
        if (!m_material || !m_quad || !effects || effects->Items().empty()) return;
        const double now = effects->Now();
        // Uzaktan yakına (saydam patlama topları).
        std::vector<std::pair<double, const EnergyEffect*>> order;
        for (const EnergyEffect& e : effects->Items())
        {
            if (now < e.birth || now - e.birth > e.life) continue;
            double d2 = 0.0;
            const double t = now - e.birth;
            for (int k = 0; k < 3; ++k) { const double d = e.position[k] + e.velocity[k] * t + 0.5 * e.acceleration[k] * t * t - origin[k] - camera[k]; d2 += d * d; }
            order.emplace_back(-d2, &e);
        }
        std::sort(order.begin(), order.end());
        // w satırı = bakış yönü × ölçek (perspektif: birim).
        float fwd[3] = { vp[3], vp[7], vp[11] };
        const float fl = Len(fwd);
        if (fl <= 1e-6f) return;   // dik izdüşümde çizilmez
        for (float& v : fwd) v /= fl;
        const float pixel = 2.0f / std::max(viewportHeight, 1.0f);   // yaklaşık açısal piksel (tan 45° / yarım yükseklik)
        for (const auto& [key, e] : order)
        {
            const float age = float(now - e->birth), a01 = std::clamp(age / std::max(e->life, 1e-3f), 0.0f, 1.0f);
            float c[3], end[3];
            for (int k = 0; k < 3; ++k)
            {
                const double t = now - e->birth, move = e->velocity[k] * t + 0.5 * e->acceleration[k] * t * t;
                c[k] = float(e->position[k] + move - origin[k]);
                end[k] = float(e->end[k] + move - origin[k]);
            }
            const float grow = e->kind == EnergyEffectKind::Fireball ? 1.0f - (1.0f - a01) * (1.0f - a01) * (1.0f - a01) : a01;
            const float radius = e->radius0 + (e->radius1 - e->radius0) * grow;
            DrawCommand cmd;
            cmd.mesh = m_quad;
            cmd.material = m_material;
            cmd.state = { DepthMode::TestOnly, BlendMode::Premultiplied, false, CullMode::None };
            float* d = cmd.constants.data.data();
            auto set = [&](int slot, float x, float y, float z, float w) { d[slot * 4] = x; d[slot * 4 + 1] = y; d[slot * 4 + 2] = z; d[slot * 4 + 3] = w; };
            const float L = e->luminance / std::max(luminanceScale, 1e-6f);
            set(0, c[0], c[1], c[2], float(int(e->kind)));
            set(1, radius, a01, e->seed, float(std::fmod(now, 1000.0)));
            set(2, e->color[0] * L, e->color[1] * L, e->color[2] * L, 0.0f);
            set(3, e->direction[0], e->direction[1], e->direction[2], 0.0f);
            if (e->kind == EnergyEffectKind::Beam)
            {
                const float ca[3] = { c[0] - camera[0], c[1] - camera[1], c[2] - camera[2] }, cb[3] = { end[0] - camera[0], end[1] - camera[1], end[2] - camera[2] };
                set(4, end[0], end[1], end[2], 0.0f);
                set(5, 0, 0, 0, std::max(2.5f * radius, 3.0f * pixel * Len(ca)));
                set(6, 0, 0, 0, std::max(2.5f * radius, 3.0f * pixel * Len(cb)));
            }
            else
            {
                // Küre: bakış derinliğine dik dilimler ("view-aligned slices", Ikits ve ark., GPU Gems böl. 39; Engel ve ark.,
                // "Real-Time Volume Graphics" böl. 3). Işın her dilimde yalnız kendi derinlik aralığında yürünür, dörtgen dilimin
                // ortasındadır: donanımın derinlik sınaması opak cisimleri hacmin içinde doğru yere yerleştirir. Dilimler
                // uzaktan yakına "over" ile birleşir; toplam, tek parça tümlevle aynıdır.
                float ref[3] = { 0.0f, 1.0f, 0.0f }, u[3], v[3];
                if (std::fabs(fwd[1]) > 0.9f) { ref[0] = 1.0f; ref[1] = 0.0f; }
                Cross(ref, fwd, u);
                const float ul = Len(u);
                for (float& x : u) x /= ul;
                Cross(fwd, u, v);
                float zc = 0.0f, uc = 0.0f, vc = 0.0f;
                for (int k = 0; k < 3; ++k) { const float o = c[k] - camera[k]; zc += o * fwd[k]; uc += o * u[k]; vc += o * v[k]; }
                constexpr float NearLimit = 0.3f;   // m
                for (int s = Slices - 1; s >= 0; --s)
                {
                    const float lo = -radius + 2.0f * radius * float(s) / float(Slices), hi = lo + 2.0f * radius / float(Slices);
                    const float z0 = std::max(zc + lo, NearLimit), z1 = zc + hi, zm = 0.5f * (z0 + z1);
                    if (z1 <= z0 || zm < depthNear || zm >= depthFar) continue;
                    // Dilimin sınır kutusu (eksene dik yarıçap ρ), dilimin orta düzlemine izdüşürülür: aralık z0 ve z1 uçlarından.
                    const float gap = lo > 0.0f ? lo : hi < 0.0f ? -hi : 0.0f, rho = std::sqrt(std::max(radius * radius - gap * gap, 0.0f)) * 1.01f;
                    const float a = zm / z0, b = zm / z1;
                    const float u0 = std::min((uc - rho) * a, (uc - rho) * b), u1 = std::max((uc + rho) * a, (uc + rho) * b);
                    const float v0 = std::min((vc - rho) * a, (vc - rho) * b), v1 = std::max((vc + rho) * a, (vc + rho) * b);
                    float q[3];
                    for (int k = 0; k < 3; ++k) q[k] = camera[k] + fwd[k] * zm + u[k] * 0.5f * (u0 + u1) + v[k] * 0.5f * (v0 + v1);
                    const float hu = 0.5f * (u1 - u0), hv = 0.5f * (v1 - v0);
                    set(4, q[0], q[1], q[2], 0.0f);
                    set(5, u[0] * hu, u[1] * hu, u[2] * hu, 0.0f);
                    set(6, v[0] * hv, v[1] * hv, v[2] * hv, 0.0f);
                    set(7, z0, z1, 1.0f / float(Slices), 0.0f);
                    set(8, fwd[0], fwd[1], fwd[2], 0.0f);
                    renderer.Submit(cmd);
                }
                continue;
            }
            renderer.Submit(std::move(cmd));
        }
    }
}

#include "ParticleRenderer.h"

#include "AtmosphereShaders.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace Nebula::Pbr
{
    namespace
    {
        // Köşe (24 float): P = (x₀ − orijin, yaş), N = (v₀, τ), C = (v_hava, tür), T0 = (köşe xy, r₀, K),
        // T1 = (renk, τ₀), T2 = (parlama sönümü, ömür, 0, 0).
        const char* VertexHLSL = R"hlsl(
cbuffer FrameData : register(b1) { float4 f[64]; };
struct VSInput { float4 P : POSITION; float4 N : NORMAL; float4 C : COLOR; float4 T0 : TEXCOORD0; float4 T1 : TEXCOORD1; float4 T2 : TEXCOORD2; };
struct VSOutput
{
    float4 Position : SV_POSITION;
    float3 Center : TEXCOORD0; float2 Corner : TEXCOORD1;
    float4 Data : TEXCOORD2;    // τ_merkez, görünürlük, yarıçap, kameraya uzaklık
    float3 Color : TEXCOORD3; float3 Right : TEXCOORD4; float3 Up : TEXCOORD5;
};
VSOutput VSMain(VSInput i)
{
    float age = i.P.w, tau = i.N.w;
    float k = tau > 0.0f ? tau * (1.0f - exp(-age / tau)) : 0.0f;
    float3 c = i.P.xyz + i.C.xyz * age + i.N.xyz * k;
    float r = sqrt(i.T0.z * i.T0.z + 4.0f * i.T0.w * age);
    float3 v = c - f[8].xyz;
    float dist = length(v);
    v /= max(dist, 1e-4f);
    float3 upRef = abs(v.y) < 0.99f ? float3(0, 1, 0) : float3(1, 0, 0);
    float3 right = normalize(cross(upRef, v));
    float3 up = cross(v, right);
    float4x4 viewProj = float4x4(f[0], f[1], f[2], f[3]);
    // Piksel altı parçacık: en az bir piksel yarıçapla çizilir, görünürlük kapladığı alan oranıyla (r_px²) çarpılır;
    // toplam örtme korunur, uzaktaki iz noktalara bölünmez (yıldız PSF'siyle aynı kural, StarField).
    float coverage = 1.0f, rDraw = r;
    {
        float4 a = mul(float4(c, 1.0f), viewProj), b = mul(float4(c + up * r, 1.0f), viewProj);
        if (a.w > 0.0f && b.w > 0.0f && f[45].z > 0.0f)
        {
            float px = length(b.xy / b.w - a.xy / a.w) * 0.5f * f[45].z;
            if (px < 1.0f) { coverage = px * px; rDraw = r / max(px, 1e-4f); }
        }
    }
    float3 w = c + (right * i.T0.x + up * i.T0.y) * rDraw;
    VSOutput o;
    o.Position = mul(float4(w, 1.0f), viewProj);
    // Derinlik sıkıştırma (depth clamp): büyük billboard uzak/yakın düzlemi aşınca donanım onu düz bir çizgiyle keser.
    // Derinlik [0, w] içine çekilir; hangi geçişin hangi pikseli yazacağına pikselde görüş derinliği (w) karar verir.
    if (o.Position.w > 0.0f) o.Position.z = clamp(o.Position.z, 0.0f, o.Position.w * 0.99999f);
    o.Center = c; o.Corner = i.T0.xy; o.Right = right; o.Up = up;
    float life = i.T2.y;
    float vis = saturate((life - age) / (0.25f * life));                       // ömür sonunda sönme
    vis *= saturate((dist - 0.5f * r) / max(r, 1e-3f));                      // kamera parçacığın içindeyse
    if (i.C.w > 0.5f) vis *= exp(-age / max(i.T2.x, 1e-3f));                  // parlamanın sönümü
    vis *= coverage;
    o.Data = float4(i.T1.w * (i.T0.z * i.T0.z) / (r * r), vis, rDraw, dist);
    o.Color = i.T1.rgb;
    return o;
}
)hlsl";
        const char* SmokePixelHLSL = R"hlsl(
cbuffer FrameData : register(b1) { float4 f[64]; };
Texture2D ExposureTex : register(t10);
struct VSOutput
{
    float4 Position : SV_POSITION;
    float3 Center : TEXCOORD0; float2 Corner : TEXCOORD1;
    float4 Data : TEXCOORD2;
    float3 Color : TEXCOORD3; float3 Right : TEXCOORD4; float3 Up : TEXCOORD5;
};
float4 PSMain(VSOutput input) : SV_TARGET
{
    float d2 = dot(input.Corner, input.Corner);
    if (d2 >= 1.0f) discard;
    float h = sqrt(1.0f - d2);
    // Gauss yoğunluklu bulut (σ = r/√12): sütun optik kalınlığı τ_merkez e^{−6d²}. τ_merkez 8'de kırpılır: üstü zaten
    // örtücüdür (e^{−8}), kırpılmazsa dörtgen kenarında bile örtücü kalır ve bulut keskin kenarlı görünür.
    float alpha = (1.0f - exp(-min(input.Data.x, 8.0f) * exp(-6.0f * d2))) * input.Data.y;
    // Kameraya dönük billboard yanlara doğru kameraya yaklaşır; yakın düzlemin kestiği yer düz çizgi olarak görünür.
    // Pikselin görüş derinliği (SV_POSITION.w) yarıçapın yarısından küçükse sönümlenir (GPU Gems 3 böl. 23, yumuşak parçacık).
    if (f[15].z > 0.5f)
    {
        if (input.Position.w < f[15].x || input.Position.w >= f[15].y) discard;   // başka kesitin aralığı
        alpha *= saturate(input.Position.w / max(0.5f * input.Data.z, 1e-3f));
    }
    if (alpha < 1e-3f) discard;
    float3 V = normalize(input.Center - f[8].xyz);
    float3 n = normalize(input.Right * input.Corner.x + input.Up * input.Corner.y - V * h);
    float3 L = normalize(f[9].xyz);
    Atmo atmo = AtmoLoad(f[40], f[41], f[42], f[43], f[44], L, f[10].rgb);
    float3 sun = f[10].rgb;
    if (atmo.on > 0.5f) sun *= AtmoSunTransmittance(atmo, input.Center);
    // YAKLAŞIK YÖNTEM: kalın, yüksek albedolu bulutta çoklu saçılma gölgeli yüzü de aydınlatır (sarma ışığı, en az %45);
    // gök ışığı Güneş ışınımının %15'i (açık gök, Güneş yüksekken tipik oran) olarak eklenir.
    float wrap = lerp(0.45f, 1.0f, saturate(0.5f + 0.5f * dot(n, L)));
    float3 color = input.Color * (sun * (wrap + 0.15f) / ATMO_PI + lerp(f[12].rgb, f[11].rgb, 0.5f + 0.5f * n.y));
    int count = (int)(f[10].w + 0.5f);
    for (int li = 0; li < 8; ++li)
    {
        if (li >= count) break;
        float4 pl = f[16 + li * 2];
        float3 toLight = pl.xyz - input.Center;
        float dist2 = max(dot(toLight, toLight), 1e-4f);
        float ratio = dist2 / max(pl.w * pl.w, 1e-6f);
        float window = saturate(1.0f - ratio * ratio);
        float3 Lp = toLight * rsqrt(dist2);
        color += input.Color * f[17 + li * 2].rgb * (window * window / dist2) * lerp(0.45f, 1.0f, saturate(0.5f + 0.5f * dot(n, Lp))) / ATMO_PI;
    }
    if (atmo.on > 0.5f && input.Data.w > 500.0f)
    {
        float3 T;
        float3 Lin = AtmoScatter(atmo, f[8].xyz, V, input.Data.w, T);
        color = color * T + Lin;
    }
    if (f[45].x > 0.5f) color *= exp2(ExposureTex.Load(int3(0, 0, 0)).r);
    return float4(color, alpha);
}
)hlsl";
        const char* GlowPixelHLSL = R"hlsl(
cbuffer FrameData : register(b1) { float4 f[64]; };
Texture2D ExposureTex : register(t10);
struct VSOutput
{
    float4 Position : SV_POSITION;
    float3 Center : TEXCOORD0; float2 Corner : TEXCOORD1;
    float4 Data : TEXCOORD2;
    float3 Color : TEXCOORD3; float3 Right : TEXCOORD4; float3 Up : TEXCOORD5;
};
float4 PSMain(VSOutput input) : SV_TARGET
{
    float d2 = dot(input.Corner, input.Corner);
    if (d2 >= 1.0f) discard;
    // Işıyan gaz, optik olarak ince: ışıklılık kiriş boyunca yoğunluk integraliyle orantılı. Yoğunluk dumandaki gibi Gauss
    // (σ = r/√12): kiriş integrali e^{−6d²}. Düzgün dolu küre (√(1−d²)) ekran beyazını aşınca keskin kenarlı daire görünür.
    // (1 − d²) dörtgen kenarında sıfıra iner.
    float3 color = input.Color * exp(-6.0f * d2) * (1.0f - d2) * input.Data.y;
    if (f[15].z > 0.5f)
    {
        if (input.Position.w < f[15].x || input.Position.w >= f[15].y) discard;
        color *= saturate(input.Position.w / max(0.5f * input.Data.z, 1e-3f));
    }
    if (f[45].x > 0.5f) color *= exp2(ExposureTex.Load(int3(0, 0, 0)).r);
    return float4(color, 1.0f);
}
)hlsl";

        const char* VertexGLSL = R"glsl(#version 330 core
layout(location = 0) in vec4 a_P;
layout(location = 1) in vec4 a_N;
layout(location = 2) in vec4 a_C;
layout(location = 3) in vec4 a_T0;
layout(location = 4) in vec4 a_T1;
layout(location = 5) in vec4 a_T2;
uniform vec4 u_Frame[64];
out vec3 v_Center; out vec2 v_Corner; out vec4 v_Data; out vec3 v_Color; out vec3 v_Right; out vec3 v_Up;
void main()
{
    float age = a_P.w, tau = a_N.w;
    float k = tau > 0.0 ? tau * (1.0 - exp(-age / tau)) : 0.0;
    vec3 c = a_P.xyz + a_C.xyz * age + a_N.xyz * k;
    float r = sqrt(a_T0.z * a_T0.z + 4.0 * a_T0.w * age);
    vec3 v = c - u_Frame[8].xyz;
    float dist = length(v);
    v /= max(dist, 1e-4);
    vec3 upRef = abs(v.y) < 0.99 ? vec3(0, 1, 0) : vec3(1, 0, 0);
    vec3 right = normalize(cross(upRef, v));
    vec3 up = cross(v, right);
    mat4 viewProj = mat4(u_Frame[0], u_Frame[1], u_Frame[2], u_Frame[3]);
    float coverage = 1.0, rDraw = r;   // piksel altı parçacık (HLSL ile aynı)
    {
        vec4 a = viewProj * vec4(c, 1.0), b = viewProj * vec4(c + up * r, 1.0);
        if (a.w > 0.0 && b.w > 0.0 && u_Frame[45].z > 0.0)
        {
            float px = length(b.xy / b.w - a.xy / a.w) * 0.5 * u_Frame[45].z;
            if (px < 1.0) { coverage = px * px; rDraw = r / max(px, 1e-4); }
        }
    }
    vec3 w = c + (right * a_T0.x + up * a_T0.y) * rDraw;
    gl_Position = viewProj * vec4(w, 1.0);
    if (gl_Position.w > 0.0) gl_Position.z = clamp(gl_Position.z, -gl_Position.w, gl_Position.w * 0.99999);   // derinlik sıkıştırma
    v_Center = c; v_Corner = a_T0.xy; v_Right = right; v_Up = up;
    float life = a_T2.y;
    float vis = clamp((life - age) / (0.25 * life), 0.0, 1.0);
    vis *= clamp((dist - 0.5 * r) / max(r, 1e-3), 0.0, 1.0);
    if (a_C.w > 0.5) vis *= exp(-age / max(a_T2.x, 1e-3));
    vis *= coverage;
    v_Data = vec4(a_T1.w * (a_T0.z * a_T0.z) / (r * r), vis, rDraw, dist);
    v_Color = a_T1.rgb;
}
)glsl";
        const char* SmokeFragmentGLSL = R"glsl(
in vec3 v_Center; in vec2 v_Corner; in vec4 v_Data; in vec3 v_Color; in vec3 v_Right; in vec3 v_Up;
out vec4 o_Color;
uniform vec4 u_Frame[64];
uniform sampler2D u_Exposure;
void main()
{
    float d2 = dot(v_Corner, v_Corner);
    if (d2 >= 1.0) discard;
    float h = sqrt(1.0 - d2);
    float alpha = (1.0 - exp(-min(v_Data.x, 8.0) * exp(-6.0 * d2))) * v_Data.y;
    if (u_Frame[15].z > 0.5)
    {
        float vw = 1.0 / gl_FragCoord.w;
        if (vw < u_Frame[15].x || vw >= u_Frame[15].y) discard;
        alpha *= clamp(vw / max(0.5 * v_Data.z, 1e-3), 0.0, 1.0);
    }
    if (alpha < 1e-3) discard;
    vec3 V = normalize(v_Center - u_Frame[8].xyz);
    vec3 n = normalize(v_Right * v_Corner.x + v_Up * v_Corner.y - V * h);
    vec3 L = normalize(u_Frame[9].xyz);
    Atmo atmo = AtmoLoad(u_Frame[40], u_Frame[41], u_Frame[42], u_Frame[43], u_Frame[44], L, u_Frame[10].rgb);
    vec3 sun = u_Frame[10].rgb;
    if (atmo.on > 0.5) sun *= AtmoSunTransmittance(atmo, v_Center);
    float wrap = mix(0.45, 1.0, clamp(0.5 + 0.5 * dot(n, L), 0.0, 1.0));
    vec3 color = v_Color * (sun * (wrap + 0.15) / ATMO_PI + mix(u_Frame[12].rgb, u_Frame[11].rgb, 0.5 + 0.5 * n.y));
    int count = int(u_Frame[10].w + 0.5);
    for (int li = 0; li < 8; ++li)
    {
        if (li >= count) break;
        vec4 pl = u_Frame[16 + li * 2];
        vec3 toLight = pl.xyz - v_Center;
        float dist2 = max(dot(toLight, toLight), 1e-4);
        float ratio = dist2 / max(pl.w * pl.w, 1e-6);
        float window = clamp(1.0 - ratio * ratio, 0.0, 1.0);
        vec3 Lp = toLight * inversesqrt(dist2);
        color += v_Color * u_Frame[17 + li * 2].rgb * (window * window / dist2) * mix(0.45, 1.0, clamp(0.5 + 0.5 * dot(n, Lp), 0.0, 1.0)) / ATMO_PI;
    }
    if (atmo.on > 0.5 && v_Data.w > 500.0)
    {
        vec3 T;
        vec3 Lin = AtmoScatter(atmo, u_Frame[8].xyz, V, v_Data.w, T);
        color = color * T + Lin;
    }
    if (u_Frame[45].x > 0.5) color *= exp2(texelFetch(u_Exposure, ivec2(0, 0), 0).r);
    o_Color = vec4(color, alpha);
}
)glsl";
        const char* GlowFragmentGLSL = R"glsl(#version 330 core
in vec3 v_Center; in vec2 v_Corner; in vec4 v_Data; in vec3 v_Color; in vec3 v_Right; in vec3 v_Up;
out vec4 o_Color;
uniform vec4 u_Frame[64];
uniform sampler2D u_Exposure;
void main()
{
    float d2 = dot(v_Corner, v_Corner);
    if (d2 >= 1.0) discard;
    vec3 color = v_Color * exp(-6.0 * d2) * (1.0 - d2) * v_Data.y;
    if (u_Frame[15].z > 0.5)
    {
        float vw = 1.0 / gl_FragCoord.w;
        if (vw < u_Frame[15].x || vw >= u_Frame[15].y) discard;
        color *= clamp(vw / max(0.5 * v_Data.z, 1e-3), 0.0, 1.0);
    }
    if (u_Frame[45].x > 0.5) color *= exp2(texelFetch(u_Exposure, ivec2(0, 0), 0).r);
    o_Color = vec4(color, 1.0);
}
)glsl";

        std::vector<VertexAttribute> Layout()
        {
            return { { VertexAttributeSemantic::Position, 0, 0, 4 }, { VertexAttributeSemantic::Normal, 1, 16, 4 },
                { VertexAttributeSemantic::Color0, 2, 32, 4 }, { VertexAttributeSemantic::TexCoord0, 3, 48, 4 },
                { VertexAttributeSemantic::TexCoord1, 4, 64, 4 }, { VertexAttributeSemantic::TexCoord2, 5, 80, 4 } };
        }
    }

    void ParticleRenderer::Initialize(Renderer& renderer)
    {
        const bool d3d = renderer.GetBackendType() == BackendType::DirectX11;
        auto make = [&](const char* name, bool smoke) {
            ShaderDescription s;
            if (d3d)
            {
                s = { ShaderLanguage::HLSL, VertexHLSL,
                      smoke ? std::string(AtmosphereHlslLut()) + AtmosphereLibrarySource() + SmokePixelHLSL : std::string(GlowPixelHLSL), name };
            }
            else
            {
                s = { ShaderLanguage::GLSL, VertexGLSL,
                      smoke ? std::string("#version 330 core\n") + AtmosphereGlslPrelude() + AtmosphereGlslLut() + AtmosphereLibrarySource() + SmokeFragmentGLSL
                            : std::string(GlowFragmentGLSL), name };
            }
            s.inputLayout = Layout();
            return renderer.CreateMaterial(renderer.CreateShader(s));
        };
        m_smoke = make("Particles Smoke", true);
        m_glow = make("Particles Glow", false);
    }

    void ParticleRenderer::Shutdown()
    {
        m_smoke.reset(); m_glow.reset(); m_smokeMesh.reset(); m_glowMesh.reset();
        m_smokeCount = m_glowCount = 0;
    }

    void ParticleRenderer::Prepare(Renderer& renderer, const ParticleSystem* particles, const double origin[3], const float camera[3])
    {
        m_smokeCount = m_glowCount = 0;
        m_smokeMesh.reset(); m_glowMesh.reset();
        if (!particles || particles->Items().empty() || !m_smoke) return;
        const double now = particles->Now();
        const double cam[3] = { origin[0] + camera[0], origin[1] + camera[1], origin[2] + camera[2] };
        struct Key { float distance; uint32_t index; };
        std::vector<Key> smoke, glow;
        const std::vector<Particle>& items = particles->Items();
        for (uint32_t i = 0; i < items.size(); ++i)
        {
            const Particle& p = items[i];
            if (now < p.birth) continue;
            double x[3];
            ParticleSystem::PositionAt(p, now, x);
            const double d = std::sqrt((x[0] - cam[0]) * (x[0] - cam[0]) + (x[1] - cam[1]) * (x[1] - cam[1]) + (x[2] - cam[2]) * (x[2] - cam[2]));
            (p.kind == ParticleKind::Glow ? glow : smoke).push_back({ float(d), i });
        }
        std::sort(smoke.begin(), smoke.end(), [](const Key& a, const Key& b) { return a.distance > b.distance; });   // arkadan öne
        auto build = [&](const std::vector<Key>& keys) -> std::shared_ptr<Mesh> {
            if (keys.empty()) return nullptr;
            MeshDescription m;
            m.topology = PrimitiveTopology::Triangles;
            m.vertexStrideBytes = 24 * sizeof(float);
            m.layout = Layout();
            m.vertices.reserve(keys.size() * 96);
            m.indices.reserve(keys.size() * 6);
            static const float corners[4][2] = { { -1, -1 }, { 1, -1 }, { 1, 1 }, { -1, 1 } };
            for (const Key& k : keys)
            {
                const Particle& p = items[k.index];
                const float age = float(now - p.birth);
                // Sabit ivme payı ½ a t² burada (çift duyarlık) konuma katılır; kalan kapalı biçim köşe shader'ındadır.
                const double half = 0.5 * double(age) * age;
                const uint32_t base = uint32_t(m.vertices.size() / 24);
                for (const auto& c : corners)
                    m.vertices.insert(m.vertices.end(), {
                        float(p.position[0] + half * p.accel[0] - origin[0]), float(p.position[1] + half * p.accel[1] - origin[1]),
                        float(p.position[2] + half * p.accel[2] - origin[2]), age,
                        p.velocity[0], p.velocity[1], p.velocity[2], p.tau,
                        p.air[0], p.air[1], p.air[2], p.kind == ParticleKind::Glow ? 1.0f : 0.0f,
                        c[0], c[1], p.radius, p.diffusion,
                        p.color[0], p.color[1], p.color[2], p.opticalDepth,
                        p.decay, p.life, 0.0f, 0.0f });
                m.indices.insert(m.indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
            }
            return renderer.CreateMesh(m);
        };
        m_smokeMesh = build(smoke);
        m_glowMesh = build(glow);
        m_smokeCount = smoke.size();
        m_glowCount = glow.size();
    }

    void ParticleRenderer::Submit(Renderer& renderer)
    {
        if (m_smokeMesh)
        {
            DrawCommand c;
            c.mesh = m_smokeMesh;
            c.material = m_smoke;
            c.state = { DepthMode::TestOnly, BlendMode::Alpha, false, CullMode::None };
            renderer.Submit(std::move(c));
        }
        if (m_glowMesh)
        {
            DrawCommand c;
            c.mesh = m_glowMesh;
            c.material = m_glow;
            c.state = { DepthMode::TestOnly, BlendMode::Additive, false, CullMode::None };
            renderer.Submit(std::move(c));
        }
    }
}

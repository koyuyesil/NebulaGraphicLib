#include "EnvironmentProbe.h"

#include "AtmosphereShaders.h"

#include <cmath>
#include <string>

namespace Nebula
{
    namespace
    {
        // İki dilde ortak (GLSL'de AtmosphereGlslPrelude ile): gerçek SH tabanı l ≤ 2 (Ramamoorthi & Hanrahan 2001, denk. 3)
        // ve piksel → yön eşlemesi (eşdikdörtgen, kutup +Y; θ satır, φ sütun).
        const char* ProbeCommon = R"probe(
#define PROBE_W 128.0
#define PROBE_H 64.0
float3 ProbeDirection(float x, float y)
{
    float phi = 6.2831853 * (x + 0.5) / PROBE_W;
    float theta = 3.1415927 * (y + 0.5) / PROBE_H;
    return float3(sin(theta) * cos(phi), cos(theta), sin(theta) * sin(phi));
}
float ShBasisK(float3 n, int k)
{
    if (k == 0) return 0.282095;
    if (k == 1) return 0.488603 * n.y;
    if (k == 2) return 0.488603 * n.z;
    if (k == 3) return 0.488603 * n.x;
    if (k == 4) return 1.092548 * n.x * n.y;
    if (k == 5) return 1.092548 * n.y * n.z;
    if (k == 6) return 0.315392 * (3.0 * n.z * n.z - 1.0);
    if (k == 7) return 1.092548 * n.x * n.z;
    return 0.546274 * (n.x * n.x - n.y * n.y);
}
)probe";

        // Işınım geçişi. Sabitler: d[0] = yoklama noktası; d[1..5] = atmosfer A0..A4; d[6] = güneş yönü; d[7] = güneş
        // ışınımı (rgb), w = yer albedosu ρ.
        const char* RadianceBody = R"probe(
float3 ProbeRadiance(float2 pixel)
{
    float3 dir = ProbeDirection(floor(pixel.x), floor(pixel.y));
    Atmo A = AtmoLoad(PD(1), PD(2), PD(3), PD(4), PD(5), normalize(PD(6).xyz), PD(7).rgb);
    float3 o = PD(0).xyz;
    float tGround = AtmoGroundDistance(A, o, dir);
    float3 T;
    float3 L = AtmoScatter(A, o, dir, tGround, T);
    if (tGround < 1e29)
    {
        // Yerin yansıttığı güneş (Lambert, Bond albedosu; YAKLAŞIK: her yerde aynı).
        float3 g = o + dir * tGround;
        float3 n = normalize(g - A.c);
        float3 e = A.sun * max(dot(n, A.sunDir), 0.0) * AtmoSunTransmittance(A, g);
        L += T * (PD(7).w / ATMO_PI) * e;
    }
    return L;
}
)probe";

        // İzdüşüm: katsayı k = Σ_y Σ_x L Y_k ΔΩ, iki geçişte. Önce satır toplamları (9 × PROBE_H hedef: texel (k, y) = Σ_x), sonra
        // satırların toplamı (9 × 1). Aynı toplam 9 uzun piksel programı yerine 576 kısa programa dağılır, GPU koşut çalışır
        // (ölçüm, GTX 950M: tek geçiş 3,3 ms).
        const char* ProjectBody = R"probe(
float3 ProbeProjectRow(float2 pixel)
{
    int k = int(floor(pixel.x)), y = int(floor(pixel.y));
    float dPhi = 6.2831853 / PROBE_W, dTheta = 3.1415927 / PROBE_H;
    float dOmega = dPhi * dTheta * sin(3.1415927 * (float(y) + 0.5) / PROBE_H);
    float3 sum = float3(0.0, 0.0, 0.0);
    for (int x = 0; x < int(PROBE_W); ++x)
        sum += PROBE_LOAD(x, y) * (ShBasisK(ProbeDirection(float(x), float(y)), k) * dOmega);
    return sum;
}
float3 ProbeProjectSum(float2 pixel)
{
    int k = int(floor(pixel.x));
    float3 sum = float3(0.0, 0.0, 0.0);
    for (int y = 0; y < int(PROBE_H); ++y) sum += PROBE_LOAD(k, y);
    return sum;
}
)probe";

        // Aynasal süzme geçişi (atlas): Karis 2013 "PrefilterEnvMap". Katman 0 (ayna) ışınımın kendisidir.
        // Çıktı 1024 ile ölçeklenir: gece ışınımı RGBA16F'in en küçük normal sayısının altında kalmasın.
        const char* PrefilterBody = R"probe(
#define PROBE_LAYERS 6.0
#define PROBE_SAMPLES 32
float3 ProbeLoadWrapped(float x, float y)
{
    float wx = x < 0.0 ? x + PROBE_W : (x >= PROBE_W ? x - PROBE_W : x);
    return PROBE_LOAD(int(wx), int(clamp(y, 0.0, PROBE_H - 1.0)));
}
float3 ProbeSampleDirection(float3 l)
{
    float phi = atan2(l.z, l.x);
    if (phi < 0.0) phi += 6.2831853;
    float x = phi / 6.2831853 * PROBE_W - 0.5, y = acos(clamp(l.y, -1.0, 1.0)) / 3.1415927 * PROBE_H - 0.5;
    float x0 = floor(x), y0 = floor(y), fx = x - x0, fy = y - y0;
    return lerp(lerp(ProbeLoadWrapped(x0, y0), ProbeLoadWrapped(x0 + 1.0, y0), fx),
                lerp(ProbeLoadWrapped(x0, y0 + 1.0), ProbeLoadWrapped(x0 + 1.0, y0 + 1.0), fx), fy);
}
float3 ProbePrefilter(float2 pixel)
{
    float layer = floor(pixel.y / PROBE_H);
    float tx = floor(pixel.x) - 1.0, ty = floor(pixel.y) - layer * PROBE_H;
    if (layer < 0.5) return ProbeLoadWrapped(tx, ty) * 1024.0;
    float3 n = ProbeDirection(tx, ty);
    float rough = layer / (PROBE_LAYERS - 1.0), a = rough * rough;
    float3 up = abs(n.y) < 0.99 ? float3(0.0, 1.0, 0.0) : float3(1.0, 0.0, 0.0);
    float3 t = normalize(cross(up, n)), b = cross(n, t);
    float3 sum = float3(0.0, 0.0, 0.0);
    float weight = 0.0;
    for (int i = 0; i < PROBE_SAMPLES; ++i)
    {
        float u = (float(i) + 0.5) / float(PROBE_SAMPLES);
        float phi = 6.2831853 * frac(float(i) * 0.61803399);
        float c2 = (1.0 - u) / (1.0 + (a * a - 1.0) * u);
        float c = sqrt(c2), s = sqrt(max(1.0 - c2, 0.0));
        float3 h = (t * cos(phi) + b * sin(phi)) * s + n * c;
        float3 l = h * (2.0 * c) - n;
        float nl = dot(n, l);
        if (nl > 0.0) { sum += ProbeSampleDirection(l) * nl; weight += nl; }
    }
    return sum / max(weight, 1e-4) * 1024.0;
}
)probe";

        const char* HlslVertex = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
Texture2D t0 : register(t0);
struct VSOutput { float4 Position : SV_POSITION; float2 UV : TEXCOORD0; };
VSOutput VSMain(uint id : SV_VertexID)
{
    float2 p = float2((id << 1) & 2, id & 2);
    VSOutput o;
    o.Position = float4(p * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    o.UV = p;
    return o;
}
#define PD(i) d[i]
#define PROBE_LOAD(x, y) t0.Load(int3(x, y, 0)).rgb
)hlsl";

        const char* GlslVertex = R"glsl(#version 330 core
void main()
{
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

        std::string GlslFragmentHeader()
        {
            return std::string("#version 330 core\n") + Pbr::AtmosphereGlslPrelude() + R"glsl(
out vec4 FragColor;
uniform vec4 u_Data[16];
uniform sampler2D u_Tex0;
uniform sampler2D u_Tex3;
#define PD(i) u_Data[i]
#define PROBE_LOAD(x, y) texelFetch(u_Tex0, ivec2(x, y), 0).rgb
#define ATMO_LUT(uv) textureLod(u_Tex3, uv, 0.0).rgb
)glsl";
        }

        ShaderDescription MakeRadianceShader(bool hlsl)
        {
            ShaderDescription d;
            d.usesVertexInput = false;
            d.debugName = "Environment Probe Radiance";
            if (hlsl)
            {
                d.language = ShaderLanguage::HLSL;
                d.vertexSource = HlslVertex;
                d.fragmentOrPixelSource = std::string(HlslVertex) + "Texture2D AtmoLutTex : register(t3);\nSamplerState AtmoLutSampler : register(s0);\n"
                    "#define ATMO_LUT(uv) AtmoLutTex.SampleLevel(AtmoLutSampler, uv, 0).rgb\n" + Pbr::AtmosphereLibrarySource() + ProbeCommon + RadianceBody +
                    "float4 PSMain(VSOutput i) : SV_TARGET { return float4(ProbeRadiance(i.Position.xy), 1.0f); }\n";
            }
            else
            {
                d.language = ShaderLanguage::GLSL;
                d.vertexSource = GlslVertex;
                d.fragmentOrPixelSource = GlslFragmentHeader() + Pbr::AtmosphereLibrarySource() + ProbeCommon + RadianceBody +
                    "void main() { FragColor = vec4(ProbeRadiance(gl_FragCoord.xy), 1.0); }\n";
            }
            return d;
        }

        ShaderDescription MakeProjectShader(bool hlsl, bool rows)
        {
            ShaderDescription d;
            d.usesVertexInput = false;
            d.debugName = rows ? "Environment Probe SH Rows" : "Environment Probe SH Sum";
            const std::string entry = rows ? "ProbeProjectRow" : "ProbeProjectSum";
            if (hlsl)
            {
                d.language = ShaderLanguage::HLSL;
                d.vertexSource = HlslVertex;
                d.fragmentOrPixelSource = std::string(HlslVertex) + ProbeCommon + ProjectBody +
                    "float4 PSMain(VSOutput i) : SV_TARGET { return float4(" + entry + "(i.Position.xy), 1.0f); }\n";
            }
            else
            {
                d.language = ShaderLanguage::GLSL;
                d.vertexSource = GlslVertex;
                d.fragmentOrPixelSource = GlslFragmentHeader() + ProbeCommon + ProjectBody +
                    "void main() { FragColor = vec4(" + entry + "(gl_FragCoord.xy), 1.0); }\n";
            }
            return d;
        }

        ShaderDescription MakePrefilterShader(bool hlsl)
        {
            ShaderDescription d;
            d.usesVertexInput = false;
            d.debugName = "Environment Probe Specular Prefilter";
            d.language = hlsl ? ShaderLanguage::HLSL : ShaderLanguage::GLSL;
            d.vertexSource = hlsl ? HlslVertex : GlslVertex;
            d.fragmentOrPixelSource = (hlsl ? std::string(HlslVertex) : GlslFragmentHeader() + "#define atan2 atan\n#define lerp mix\n#define frac fract\n") + ProbeCommon + PrefilterBody +
                (hlsl ? "float4 PSMain(VSOutput i) : SV_TARGET { return float4(ProbePrefilter(i.Position.xy), 1.0f); }\n"
                      : "void main() { FragColor = vec4(ProbePrefilter(gl_FragCoord.xy), 1.0); }\n");
            return d;
        }

        void Set(DrawConstants& c, int slot, float x, float y, float z, float w)
        {
            float* p = c.data.data() + slot * 4;
            p[0] = x; p[1] = y; p[2] = z; p[3] = w;
        }

        double Basis(const double n[3], int k)
        {
            switch (k)
            {
            case 0: return 0.282095;
            case 1: return 0.488603 * n[1];
            case 2: return 0.488603 * n[2];
            case 3: return 0.488603 * n[0];
            case 4: return 1.092548 * n[0] * n[1];
            case 5: return 1.092548 * n[1] * n[2];
            case 6: return 0.315392 * (3.0 * n[2] * n[2] - 1.0);
            case 7: return 1.092548 * n[0] * n[2];
            default: return 0.546274 * (n[0] * n[0] - n[1] * n[1]);
            }
        }
    }

    void EnvironmentProbe::Initialize(Renderer& renderer)
    {
        const bool hlsl = renderer.GetBackendType() == BackendType::DirectX11;
        m_radianceShader = renderer.CreateShader(MakeRadianceShader(hlsl));
        m_rowShader = renderer.CreateShader(MakeProjectShader(hlsl, true));
        m_sumShader = renderer.CreateShader(MakeProjectShader(hlsl, false));
        m_rendered = false;
        m_prefilterShader = renderer.CreateShader(MakePrefilterShader(hlsl));
        RenderTargetDescription r{};
        r.width = Width;
        r.height = Height;
        r.format = TextureFormat::RGBA32F;
        r.debugName = "Environment Probe Radiance";
        m_radiance = renderer.CreateRenderTarget(r);
        RenderTargetDescription c{};
        c.width = 9;
        c.height = 1;
        c.format = TextureFormat::RGBA32F;
        c.debugName = "Environment Probe SH9";
        m_coefficients = renderer.CreateRenderTarget(c);
        c.height = Height;
        c.debugName = "Environment Probe SH9 Rows";
        m_rows = renderer.CreateRenderTarget(c);
        RenderTargetDescription s{};
        s.width = SpecularWidth;
        s.height = SpecularHeight;
        s.format = TextureFormat::RGBA16F;   // doğrusal süzme her donanımda var (RGBA32F'te isteğe bağlı)
        s.debugName = "Environment Probe Specular";
        m_specular = renderer.CreateRenderTarget(s);
    }

    void EnvironmentProbe::Shutdown()
    {
        m_radianceShader.reset();
        m_rowShader.reset();
        m_sumShader.reset();
        m_rows.reset();
        m_lastLut.reset();
        m_rendered = false;
        m_prefilterShader.reset();
        m_specular.reset();
        m_radiance.reset();
        m_coefficients.reset();
    }

    void EnvironmentProbe::Render(Renderer& renderer, const float atmoVec[5][4], const float sunDir[3], const float sun[3], const float origin[3],
        float groundAlbedo, const std::shared_ptr<Texture>& lut)
    {
        if (!m_radianceShader || !m_rowShader || !m_sumShader || !m_prefilterShader) return;
        FullscreenPass radiance;
        radiance.shader = m_radianceShader;
        radiance.texture = lut;
        Set(radiance.constants, 0, origin[0], origin[1], origin[2], 0.0f);
        for (int i = 0; i < 5; ++i) Set(radiance.constants, 1 + i, atmoVec[i][0], atmoVec[i][1], atmoVec[i][2], atmoVec[i][3]);
        Set(radiance.constants, 6, sunDir[0], sunDir[1], sunDir[2], 0.0f);
        Set(radiance.constants, 7, sun[0], sun[1], sun[2], groundAlbedo);
        // Girdiler bit bit aynıysa sonuç da aynıdır (duraklatılmış oyun, durağan sahne): yeniden hesaplanmaz.
        if (m_rendered && m_lastLut == lut && m_lastInputs == radiance.constants.data) return;
        m_lastInputs = radiance.constants.data;
        m_lastLut = lut;
        m_rendered = true;
        renderer.BeginRenderPass(m_radiance, nullptr, false);
        renderer.DrawFullscreen(radiance);

        FullscreenPass rows;
        rows.shader = m_rowShader;
        rows.inputs[0] = m_radiance;
        renderer.BeginRenderPass(m_rows, nullptr, false);
        renderer.DrawFullscreen(rows);
        FullscreenPass project;
        project.shader = m_sumShader;
        project.inputs[0] = m_rows;
        renderer.BeginRenderPass(m_coefficients, nullptr, false);
        renderer.DrawFullscreen(project);

        FullscreenPass prefilter;
        prefilter.shader = m_prefilterShader;
        prefilter.inputs[0] = m_radiance;
        renderer.BeginRenderPass(m_specular, nullptr, false);
        renderer.DrawFullscreen(prefilter);
    }

    void ProjectSh9(const float* radianceRgba, uint32_t width, uint32_t height, float coefficients[9][3])
    {
        double sum[9][3] = {};
        const double pi = 3.14159265358979323846;
        const double dPhi = 2.0 * pi / width, dTheta = pi / height;
        for (uint32_t y = 0; y < height; ++y)
        {
            const double theta = pi * (y + 0.5) / height;
            const double dOmega = dPhi * dTheta * std::sin(theta);
            for (uint32_t x = 0; x < width; ++x)
            {
                const double phi = 2.0 * pi * (x + 0.5) / width;
                const double n[3] = { std::sin(theta) * std::cos(phi), std::cos(theta), std::sin(theta) * std::sin(phi) };
                const float* L = radianceRgba + (size_t(y) * width + x) * 4;
                for (int k = 0; k < 9; ++k)
                {
                    const double w = Basis(n, k) * dOmega;
                    for (int c = 0; c < 3; ++c) sum[k][c] += L[c] * w;
                }
            }
        }
        for (int k = 0; k < 9; ++k)
            for (int c = 0; c < 3; ++c) coefficients[k][c] = static_cast<float>(sum[k][c]);
    }

    void EvaluateShIrradiance(const float coefficients[9][3], const float n[3], float out[3])
    {
        const double pi = 3.14159265358979323846;
        const double a[9] = { pi, 2.0 * pi / 3.0, 2.0 * pi / 3.0, 2.0 * pi / 3.0, pi / 4.0, pi / 4.0, pi / 4.0, pi / 4.0, pi / 4.0 };
        const double nd[3] = { n[0], n[1], n[2] };
        for (int c = 0; c < 3; ++c)
        {
            double e = 0.0;
            for (int k = 0; k < 9; ++k) e += a[k] * Basis(nd, k) * coefficients[k][c];
            out[c] = static_cast<float>(e);
        }
    }
}

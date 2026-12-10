#include "PostProcessChain.h"

#include <algorithm>
#include <string>

namespace Nebula
{
    namespace
    {
        // Sabit düzeni (vec4 indeksleri):
        //   0 : xy = kaynak dokunun texel boyutu (1/genişlik, 1/yükseklik), z = filtre yarıçapı
        //   1 : x = eşik, y = diz, z = Karis ortalaması (1/0), w = eşik uygula (1/0)
        //   2 : x = bloom yoğunluğu, y = pozlama, z = ton eşleyici, w = bloom açık (1/0)

        // ---------------- HLSL ----------------
        const char* HlslCommon = R"hlsl(
cbuffer PostData : register(b0) { float4 d[16]; };
Texture2D    t0 : register(t0);
Texture2D    t1 : register(t1);
SamplerState s0 : register(s0);
struct VSOutput { float4 Position : SV_POSITION; float2 UV : TEXCOORD0; };

// Tek üçgenle tam ekran: köşeler (0,0) (2,0) (0,2) -> ekranı kaplayan büyük üçgen.
VSOutput VSMain(uint id : SV_VertexID)
{
    float2 p = float2((id << 1) & 2, id & 2);
    VSOutput o;
    o.Position = float4(p * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    o.UV = p;
    return o;
}

float3 Sample0(float2 uv) { return t0.SampleLevel(s0, uv, 0).rgb; }
float3 Sample1(float2 uv) { return t1.SampleLevel(s0, uv, 0).rgb; }
float  Luma(float3 c)     { return dot(c, float3(0.2126f, 0.7152f, 0.0722f)); } // Rec.709
)hlsl";

        const char* HlslDownsample = R"hlsl(
float KarisWeight(float3 c) { return 1.0f / (1.0f + Luma(c)); }

float3 QuadraticThreshold(float3 c, float threshold, float knee)
{
    float br = max(c.r, max(c.g, c.b));
    float rq = clamp(br - threshold + knee, 0.0f, 2.0f * knee);
    rq = (rq * rq) / (4.0f * knee + 1e-5f);
    return c * (max(rq, br - threshold) / max(br, 1e-5f));
}

float4 PSMain(VSOutput i) : SV_TARGET
{
    float2 ts = d[0].xy;
    float2 uv = i.UV;
    // 13 dokunuş (Jimenez 2014): 4 adet 2x2 kutu köşelerde + 1 adet ortada.
    float3 a = Sample0(uv + ts * float2(-2,  2)), b = Sample0(uv + ts * float2(0,  2)), c = Sample0(uv + ts * float2(2,  2));
    float3 e = Sample0(uv + ts * float2(-2,  0)), f = Sample0(uv),                       g = Sample0(uv + ts * float2(2,  0));
    float3 h = Sample0(uv + ts * float2(-2, -2)), k = Sample0(uv + ts * float2(0, -2)), m = Sample0(uv + ts * float2(2, -2));
    float3 j = Sample0(uv + ts * float2(-1,  1)), l = Sample0(uv + ts * float2(1,  1));
    float3 n = Sample0(uv + ts * float2(-1, -1)), o = Sample0(uv + ts * float2(1, -1));

    float3 g0 = (j + l + n + o) * 0.25f; // merkez kutu, ağırlık 0.5
    float3 g1 = (a + b + e + f) * 0.25f; // köşe kutular, her biri 0.125
    float3 g2 = (b + c + f + g) * 0.25f;
    float3 g3 = (e + f + h + k) * 0.25f;
    float3 g4 = (f + g + k + m) * 0.25f;

    float3 result;
    if (d[1].z > 0.5f)
    {
        // İlk kademede Karis ortalaması: tek bir çok parlak pikselin titremesini (firefly) bastırır.
        float w0 = 0.5f * KarisWeight(g0), w1 = 0.125f * KarisWeight(g1), w2 = 0.125f * KarisWeight(g2);
        float w3 = 0.125f * KarisWeight(g3), w4 = 0.125f * KarisWeight(g4);
        result = (g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + g4 * w4) / (w0 + w1 + w2 + w3 + w4);
    }
    else
    {
        result = g0 * 0.5f + (g1 + g2 + g3 + g4) * 0.125f;
    }
    if (d[1].w > 0.5f) result = QuadraticThreshold(result, d[1].x, d[1].y);
    return float4(max(result, 0.0f), 1.0f);
}
)hlsl";

        const char* HlslUpsample = R"hlsl(
float4 PSMain(VSOutput i) : SV_TARGET
{
    // 3x3 çadır filtresi (Jimenez 2014); sonuç bir üst kademeye eklemeli karışımla eklenir.
    float2 r = d[0].xy * d[0].z;
    float2 uv = i.UV;
    float3 s = Sample0(uv) * 4.0f;
    s += (Sample0(uv + float2(0, r.y)) + Sample0(uv + float2(-r.x, 0)) + Sample0(uv + float2(r.x, 0)) + Sample0(uv + float2(0, -r.y))) * 2.0f;
    s += Sample0(uv + float2(-r.x, r.y)) + Sample0(uv + float2(r.x, r.y)) + Sample0(uv + float2(-r.x, -r.y)) + Sample0(uv + float2(r.x, -r.y));
    return float4(s * (1.0f / 16.0f), 1.0f);
}
)hlsl";

        const char* HlslComposite = R"hlsl(
float3 Tent1(float2 uv, float2 r)
{
    float3 s = Sample1(uv) * 4.0f;
    s += (Sample1(uv + float2(0, r.y)) + Sample1(uv + float2(-r.x, 0)) + Sample1(uv + float2(r.x, 0)) + Sample1(uv + float2(0, -r.y))) * 2.0f;
    s += Sample1(uv + float2(-r.x, r.y)) + Sample1(uv + float2(r.x, r.y)) + Sample1(uv + float2(-r.x, -r.y)) + Sample1(uv + float2(r.x, -r.y));
    return s * (1.0f / 16.0f);
}

float3 AcesFitted(float3 x) // Narkowicz 2015
{
    return saturate((x * (2.51f * x + 0.03f)) / (x * (2.43f * x + 0.59f) + 0.14f));
}

float3 ReinhardLuminance(float3 c) // Reinhard 2002, Ld = L / (1 + L)
{
    float l = Luma(c);
    return c * ((1.0f / (1.0f + l)));
}

float3 LinearToSrgb(float3 c) // IEC 61966-2-1
{
    c = saturate(c);
    float3 lo = c * 12.92f;
    float3 hi = 1.055f * pow(c, 1.0f / 2.4f) - 0.055f;
    return float3(c.r <= 0.0031308f ? lo.r : hi.r, c.g <= 0.0031308f ? lo.g : hi.g, c.b <= 0.0031308f ? lo.b : hi.b);
}

float4 PSMain(VSOutput i) : SV_TARGET
{
    float3 hdr = Sample0(i.UV);
    if (d[2].w > 0.5f) hdr += Tent1(i.UV, d[0].xy * d[0].z) * d[2].x;
    hdr *= d[2].y;

    int toneMapper = (int)(d[2].z + 0.5f);
    float3 ldr;
    if (toneMapper == 2)      ldr = AcesFitted(hdr);
    else if (toneMapper == 1) ldr = ReinhardLuminance(hdr);
    else                      ldr = saturate(hdr);
    return float4(LinearToSrgb(ldr), 1.0f);
}
)hlsl";

        // ---------------- GLSL ----------------
        const char* GlslVertex = R"glsl(#version 330 core
out vec2 v_UV;
// Tek üçgenle tam ekran: köşeler (0,0) (2,0) (0,2) -> ekranı kaplayan büyük üçgen.
void main()
{
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    v_UV = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

        const char* GlslCommon = R"glsl(#version 330 core
in vec2 v_UV;
out vec4 FragColor;
uniform vec4 u_Data[16];
uniform sampler2D u_Tex0;
uniform sampler2D u_Tex1;
vec3 Sample0(vec2 uv) { return textureLod(u_Tex0, uv, 0.0).rgb; }
vec3 Sample1(vec2 uv) { return textureLod(u_Tex1, uv, 0.0).rgb; }
float Luma(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); } // Rec.709
)glsl";

        const char* GlslDownsample = R"glsl(
float KarisWeight(vec3 c) { return 1.0 / (1.0 + Luma(c)); }

vec3 QuadraticThreshold(vec3 c, float threshold, float knee)
{
    float br = max(c.r, max(c.g, c.b));
    float rq = clamp(br - threshold + knee, 0.0, 2.0 * knee);
    rq = (rq * rq) / (4.0 * knee + 1e-5);
    return c * (max(rq, br - threshold) / max(br, 1e-5));
}

void main()
{
    vec2 ts = u_Data[0].xy;
    vec2 uv = v_UV;
    vec3 a = Sample0(uv + ts * vec2(-2.0,  2.0)), b = Sample0(uv + ts * vec2(0.0,  2.0)), c = Sample0(uv + ts * vec2(2.0,  2.0));
    vec3 e = Sample0(uv + ts * vec2(-2.0,  0.0)), f = Sample0(uv),                         g = Sample0(uv + ts * vec2(2.0,  0.0));
    vec3 h = Sample0(uv + ts * vec2(-2.0, -2.0)), k = Sample0(uv + ts * vec2(0.0, -2.0)), m = Sample0(uv + ts * vec2(2.0, -2.0));
    vec3 j = Sample0(uv + ts * vec2(-1.0,  1.0)), l = Sample0(uv + ts * vec2(1.0,  1.0));
    vec3 n = Sample0(uv + ts * vec2(-1.0, -1.0)), o = Sample0(uv + ts * vec2(1.0, -1.0));

    vec3 g0 = (j + l + n + o) * 0.25;
    vec3 g1 = (a + b + e + f) * 0.25;
    vec3 g2 = (b + c + f + g) * 0.25;
    vec3 g3 = (e + f + h + k) * 0.25;
    vec3 g4 = (f + g + k + m) * 0.25;

    vec3 result;
    if (u_Data[1].z > 0.5)
    {
        float w0 = 0.5 * KarisWeight(g0), w1 = 0.125 * KarisWeight(g1), w2 = 0.125 * KarisWeight(g2);
        float w3 = 0.125 * KarisWeight(g3), w4 = 0.125 * KarisWeight(g4);
        result = (g0 * w0 + g1 * w1 + g2 * w2 + g3 * w3 + g4 * w4) / (w0 + w1 + w2 + w3 + w4);
    }
    else
    {
        result = g0 * 0.5 + (g1 + g2 + g3 + g4) * 0.125;
    }
    if (u_Data[1].w > 0.5) result = QuadraticThreshold(result, u_Data[1].x, u_Data[1].y);
    FragColor = vec4(max(result, vec3(0.0)), 1.0);
}
)glsl";

        const char* GlslUpsample = R"glsl(
void main()
{
    vec2 r = u_Data[0].xy * u_Data[0].z;
    vec2 uv = v_UV;
    vec3 s = Sample0(uv) * 4.0;
    s += (Sample0(uv + vec2(0.0, r.y)) + Sample0(uv + vec2(-r.x, 0.0)) + Sample0(uv + vec2(r.x, 0.0)) + Sample0(uv + vec2(0.0, -r.y))) * 2.0;
    s += Sample0(uv + vec2(-r.x, r.y)) + Sample0(uv + vec2(r.x, r.y)) + Sample0(uv + vec2(-r.x, -r.y)) + Sample0(uv + vec2(r.x, -r.y));
    FragColor = vec4(s * (1.0 / 16.0), 1.0);
}
)glsl";

        const char* GlslComposite = R"glsl(
vec3 Tent1(vec2 uv, vec2 r)
{
    vec3 s = Sample1(uv) * 4.0;
    s += (Sample1(uv + vec2(0.0, r.y)) + Sample1(uv + vec2(-r.x, 0.0)) + Sample1(uv + vec2(r.x, 0.0)) + Sample1(uv + vec2(0.0, -r.y))) * 2.0;
    s += Sample1(uv + vec2(-r.x, r.y)) + Sample1(uv + vec2(r.x, r.y)) + Sample1(uv + vec2(-r.x, -r.y)) + Sample1(uv + vec2(r.x, -r.y));
    return s * (1.0 / 16.0);
}

vec3 AcesFitted(vec3 x)
{
    return clamp((x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14), 0.0, 1.0);
}

vec3 ReinhardLuminance(vec3 c)
{
    float l = Luma(c);
    return c * (1.0 / (1.0 + l));
}

vec3 LinearToSrgb(vec3 c)
{
    c = clamp(c, 0.0, 1.0);
    vec3 lo = c * 12.92;
    vec3 hi = 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055;
    return mix(hi, lo, vec3(lessThanEqual(c, vec3(0.0031308))));
}

void main()
{
    vec3 hdr = Sample0(v_UV);
    if (u_Data[2].w > 0.5) hdr += Tent1(v_UV, u_Data[0].xy * u_Data[0].z) * u_Data[2].x;
    hdr *= u_Data[2].y;

    int toneMapper = int(u_Data[2].z + 0.5);
    vec3 ldr;
    if (toneMapper == 2)      ldr = AcesFitted(hdr);
    else if (toneMapper == 1) ldr = ReinhardLuminance(hdr);
    else                      ldr = clamp(hdr, 0.0, 1.0);
    FragColor = vec4(LinearToSrgb(ldr), 1.0);
}
)glsl";

        ShaderDescription MakeShader(BackendType backend, const char* hlslBody, const char* glslBody, const char* name)
        {
            ShaderDescription d;
            d.usesVertexInput = false;
            d.debugName = name;
            if (backend == BackendType::DirectX11)
            {
                d.language = ShaderLanguage::HLSL;
                d.vertexSource = HlslCommon;
                d.fragmentOrPixelSource = std::string(HlslCommon) + hlslBody;
            }
            else
            {
                d.language = ShaderLanguage::GLSL;
                d.vertexSource = GlslVertex;
                d.fragmentOrPixelSource = std::string(GlslCommon) + glslBody;
            }
            return d;
        }

        void SetVec4(DrawConstants& c, int slot, float x, float y, float z, float w)
        {
            float* p = c.data.data() + slot * 4;
            p[0] = x; p[1] = y; p[2] = z; p[3] = w;
        }
    }

    void PostProcessChain::Initialize(Renderer& renderer)
    {
        m_renderer = &renderer;
        const BackendType backend = renderer.GetBackendType();
        m_downsampleShader = renderer.CreateShader(MakeShader(backend, HlslDownsample, GlslDownsample, "Bloom Downsample (13-tap)"));
        m_upsampleShader = renderer.CreateShader(MakeShader(backend, HlslUpsample, GlslUpsample, "Bloom Upsample (tent)"));
        m_compositeShader = renderer.CreateShader(MakeShader(backend, HlslComposite, GlslComposite, "Composite + Tonemap"));
    }

    void PostProcessChain::Resize(uint32_t width, uint32_t height, uint32_t sampleCount)
    {
        width = std::max(1u, width);
        height = std::max(1u, height);
        sampleCount = std::max(1u, std::min(sampleCount, m_renderer->GetMaxSampleCount()));
        if (m_scene && width == m_width && height == m_height && sampleCount == m_sampleCount)
        {
            return;
        }
        m_width = width;
        m_height = height;

        RenderTargetDescription scene{};
        scene.width = width;
        scene.height = height;
        scene.format = TextureFormat::RGBA16F;
        scene.sampleCount = sampleCount;
        scene.withDepth = true;
        scene.debugName = "Scene HDR";
        m_scene = m_renderer->CreateRenderTarget(scene);
        m_sampleCount = m_scene->GetDescription().sampleCount;

        if (m_sampleCount > 1)
        {
            RenderTargetDescription resolved = scene;
            resolved.sampleCount = 1;
            resolved.withDepth = false;
            resolved.debugName = "Scene HDR Resolved";
            m_sceneResolved = m_renderer->CreateRenderTarget(resolved);
        }
        else
        {
            m_sceneResolved.reset();
        }

        m_bloomLevels.clear();
        uint32_t w = width, h = height;
        for (int level = 0; level < 8; ++level)
        {
            w = std::max(1u, w / 2);
            h = std::max(1u, h / 2);
            if (std::min(w, h) < 2) break;
            RenderTargetDescription d{};
            d.width = w;
            d.height = h;
            d.format = TextureFormat::RGBA16F;
            d.debugName = "Bloom Level " + std::to_string(level);
            m_bloomLevels.push_back(m_renderer->CreateRenderTarget(d));
        }
    }

    void PostProcessChain::Shutdown()
    {
        m_bloomLevels.clear();
        m_sceneResolved.reset();
        m_scene.reset();
        m_downsampleShader.reset();
        m_upsampleShader.reset();
        m_compositeShader.reset();
        m_renderer = nullptr;
    }

    void PostProcessChain::BeginScene(const float clearColorLinear[4])
    {
        m_renderer->BeginRenderPass(m_scene, clearColorLinear, true);
    }

    void PostProcessChain::Finish(const PostProcessSettings& settings, const std::shared_ptr<RenderTarget>& output)
    {
        // 1) MSAA çöz
        std::shared_ptr<RenderTarget> source = m_scene;
        if (m_sampleCount > 1)
        {
            m_renderer->ResolveRenderTarget(m_scene, m_sceneResolved);
            source = m_sceneResolved;
        }

        const size_t levelCount = std::min(m_bloomLevels.size(), static_cast<size_t>(std::max(1, settings.bloomMaxLevels)));
        const bool bloom = settings.bloomEnabled && levelCount > 0;

        if (bloom)
        {
            // 2) Aşağı örnekleme zinciri: tam çözünürlük -> 1/2 -> 1/4 ...
            std::shared_ptr<RenderTarget> input = source;
            for (size_t i = 0; i < levelCount; ++i)
            {
                const auto& in = input->GetDescription();
                FullscreenPass pass;
                pass.shader = m_downsampleShader;
                pass.inputs[0] = input;
                SetVec4(pass.constants, 0, 1.0f / in.width, 1.0f / in.height, 0.0f, 0.0f);
                const bool first = i == 0;
                // Unity'deki tanım: diz = eşik * yumuşaklık. Diz eşikten büyük olamaz, yoksa eşiğin
                // altındaki (neredeyse siyah) pikseller de eğriden pay alır ve tüm ekran puslanır.
                const float knee = settings.bloomThreshold * std::clamp(settings.bloomSoftKnee, 0.0f, 1.0f);
                SetVec4(pass.constants, 1, settings.bloomThreshold, knee, first ? 1.0f : 0.0f, first ? 1.0f : 0.0f);
                m_renderer->BeginRenderPass(m_bloomLevels[i], nullptr, false);
                m_renderer->DrawFullscreen(pass);
                input = m_bloomLevels[i];
            }

            // 3) Yukarı örnekleme: en küçük kademeden başlayıp bir üst kademeye eklemeli karıştır.
            for (size_t i = levelCount - 1; i > 0; --i)
            {
                const auto& in = m_bloomLevels[i]->GetDescription();
                FullscreenPass pass;
                pass.shader = m_upsampleShader;
                pass.inputs[0] = m_bloomLevels[i];
                pass.blend = BlendMode::Additive;
                SetVec4(pass.constants, 0, 1.0f / in.width, 1.0f / in.height, settings.bloomRadius, 0.0f);
                m_renderer->BeginRenderPass(m_bloomLevels[i - 1], nullptr, false);
                m_renderer->DrawFullscreen(pass);
            }
        }

        // 4) Birleştir + ton eşle + sRGB -> back buffer
        FullscreenPass composite;
        composite.shader = m_compositeShader;
        composite.inputs[0] = source;
        if (bloom)
        {
            composite.inputs[1] = m_bloomLevels[0];
            const auto& b0 = m_bloomLevels[0]->GetDescription();
            SetVec4(composite.constants, 0, 1.0f / b0.width, 1.0f / b0.height, settings.bloomRadius, 0.0f);
        }
        SetVec4(composite.constants, 2, settings.bloomIntensity, settings.exposure,
            static_cast<float>(settings.toneMapper), bloom ? 1.0f : 0.0f);
        m_renderer->BeginRenderPass(output, nullptr, false);
        m_renderer->DrawFullscreen(composite);
    }
}

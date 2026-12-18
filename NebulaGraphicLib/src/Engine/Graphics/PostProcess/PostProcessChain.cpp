#include "PostProcessChain.h"

#include <algorithm>
#include <cmath>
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

        // ---- Otomatik pozlama (göz uyumu) ----
        // Ölçüm (pozlama değeri dokusu, 1×1 RGBA32F): r = log2 E (bu karede sahneye uygulanan ön pozlama), g = ölçülen
        // log2 L, b = geçerli (1). Sahnenin HDR değerleri E ile çarpılmış durumdadır (ön pozlama), gerçek ışıklılık L/E.
        // 1) LogLum: 1/16 çözünürlük; her texel kendi 16×16 izdüşümünden 4×4 çift doğrusal dokunuşun ortalama
        //    ışıklılığını alır (önce ortalama, sonra logaritma), log2(L/E) yazar; L = 0 ise −1000 (ölçüme girmez).
        // 2) Histogram: 64×1, her piksel bir kutu (log2 aralığı [d1.x, d1.y)); bütün LogLum texel'lerini sayar.
        //    Ölçüm kipi (d0.z): 0 ortalama (her texel 1), 1 merkez ağırlıklı: texel ağırlığı
        //    w = exp(−r²/(2σ²)), r ekran merkezine uzaklık (kısa kenara göre normalize), σ = d0.w. Fotoğraf makinelerinin merkez
        //    ağırlıklı ölçümü; Unity HDRP "Exposure: Metering Mode = Center Weighted" ile aynı yöntem. Uzayda ekranın
        //    çoğu sönük gök arka planıyken ortalama ölçüm pozlamayı üst sınıra iter ve görüş merkezindeki güneşli aracı
        //    patlatır; merkez ağırlığı ölçümü ilgilenilen nesneye kaydırır.
        // 3) Uyum (1×1): yüzdelik penceresindeki kutuların log-ortalaması log2 L̄ (geometrik ortalama: Reinhard ve ark.
        //    2002, denk. 1; histogram ölçümü: Real-Time Rendering 4. bs. §8.2.1). Log-ortalama küçük ama çok parlak alanlara
        //    (Güneş diski, itici alevi) dayanıklıdır; histogram aralığının altı (boşluk, ışıksız yer) ölçüme girmez.
        //    Hedef log2 E = log2(anahtar) − log2 L̄ (Reinhard ve ark. 2002, denk. 2, anahtar a = 0,18),
        //    [EV_min, EV_max] aralığında. Zamanla uyum üstel: E ← E + (E* − E)(1 − e^{−Δt/τ})
        //    (Krawczyk, Myszkowski & Seidel 2005, "Perceptual Effects in Real-Time Tone Mapping"; log2 uzayında).
        const char* HlslLogLum = R"hlsl(
float4 PSMain(VSOutput i) : SV_TARGET
{
    float2 ts = d[0].xy;
    float3 sum = float3(0, 0, 0);
    [unroll] for (int y = 0; y < 4; ++y)
        [unroll] for (int x = 0; x < 4; ++x)
            sum += Sample0(i.UV + ts * float2(x * 4 - 6, y * 4 - 6));
    float l = Luma(sum / 16.0f);
    float e = d[1].x > 0.5f ? exp2(t1.Load(int3(0, 0, 0)).r) : 1.0f;
    return float4(l > 0.0f ? log2(l / e) : -1000.0f, 0, 0, 1);
}
)hlsl";

        const char* HlslHistogram = R"hlsl(
float4 PSMain(VSOutput i) : SV_TARGET
{
    int bin = (int)(i.UV.x * 64.0f);
    float step = (d[1].y - d[1].x) / 64.0f;
    float lo = d[1].x + step * bin;
    float hi = bin == 63 ? 1e30f : lo + step;
    int w = (int)d[0].x, h = (int)d[0].y;
    float inv = 1.0f / (float)min(w, h);
    float k = d[0].z > 0.5f ? 0.5f / (d[0].w * d[0].w) : 0.0f;
    float count = 0.0f;
    [loop] for (int y = 0; y < h; ++y)
        [loop] for (int x = 0; x < w; ++x)
        {
            float l = t0.Load(int3(x, y, 0)).r;
            float2 r = (float2(x + 0.5f, y + 0.5f) - 0.5f * float2(w, h)) * inv;
            if (l >= lo && l < hi) count += exp(-k * dot(r, r));
        }
    return float4(count, 0, 0, 1);
}
)hlsl";

        const char* HlslAdapt = R"hlsl(
float4 PSMain(VSOutput i) : SV_TARGET
{
    float4 prev = t1.Load(int3(0, 0, 0));
    float step = (d[0].y - d[0].x) / 64.0f;
    float total = 0.0f;
    [loop] for (int b = 0; b < 64; ++b) total += t0.Load(int3(b, 0, 0)).r;
    if (total < 1.0f) return prev.b > 0.5f ? prev : float4(0, 0, 0, 1);
    float lowN = total * d[1].x, highN = total * d[1].y;
    float acc = 0.0f, sumW = 0.0f, sumL = 0.0f;
    [loop] for (int k = 0; k < 64; ++k)
    {
        float c = t0.Load(int3(k, 0, 0)).r;
        float inside = max(0.0f, min(acc + c, highN) - max(acc, lowN));
        sumW += inside;
        sumL += inside * (d[0].x + step * (k + 0.5f));
        acc += c;
    }
    float logL = sumL / max(sumW, 1e-6f);
    float target = clamp(d[2].x - logL, d[2].y, d[2].z);
    float logE = target;
    if (prev.b > 0.5f && d[3].w < 0.5f)
    {
        float tau = target > prev.r ? d[3].y : d[3].z;
        logE = prev.r + (target - prev.r) * (1.0f - exp(-d[3].x / max(tau, 1e-3f)));
    }
    return float4(logE, logL, 1, 1);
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

        const char* GlslLogLum = R"glsl(
void main()
{
    vec2 ts = u_Data[0].xy;
    vec3 sum = vec3(0.0);
    for (int y = 0; y < 4; ++y)
        for (int x = 0; x < 4; ++x)
            sum += Sample0(v_UV + ts * vec2(float(x * 4 - 6), float(y * 4 - 6)));
    float l = Luma(sum / 16.0);
    float e = u_Data[1].x > 0.5 ? exp2(texelFetch(u_Tex1, ivec2(0, 0), 0).r) : 1.0;
    FragColor = vec4(l > 0.0 ? log2(l / e) : -1000.0, 0.0, 0.0, 1.0);
}
)glsl";

        const char* GlslHistogram = R"glsl(
void main()
{
    int bin = int(v_UV.x * 64.0);
    float stepSize = (u_Data[1].y - u_Data[1].x) / 64.0;
    float lo = u_Data[1].x + stepSize * float(bin);
    float hi = bin == 63 ? 1e30 : lo + stepSize;
    int w = int(u_Data[0].x), h = int(u_Data[0].y);
    float inv = 1.0 / float(min(w, h));
    float k = u_Data[0].z > 0.5 ? 0.5 / (u_Data[0].w * u_Data[0].w) : 0.0;
    float count = 0.0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            float l = texelFetch(u_Tex0, ivec2(x, y), 0).r;
            vec2 r = (vec2(float(x) + 0.5, float(y) + 0.5) - 0.5 * vec2(float(w), float(h))) * inv;
            if (l >= lo && l < hi) count += exp(-k * dot(r, r));
        }
    FragColor = vec4(count, 0.0, 0.0, 1.0);
}
)glsl";

        const char* GlslAdapt = R"glsl(
void main()
{
    vec4 prev = texelFetch(u_Tex1, ivec2(0, 0), 0);
    float stepSize = (u_Data[0].y - u_Data[0].x) / 64.0;
    float total = 0.0;
    for (int b = 0; b < 64; ++b) total += texelFetch(u_Tex0, ivec2(b, 0), 0).r;
    if (total < 1.0) { FragColor = prev.b > 0.5 ? prev : vec4(0.0, 0.0, 0.0, 1.0); return; }
    float lowN = total * u_Data[1].x, highN = total * u_Data[1].y;
    float acc = 0.0, sumW = 0.0, sumL = 0.0;
    for (int k = 0; k < 64; ++k)
    {
        float c = texelFetch(u_Tex0, ivec2(k, 0), 0).r;
        float inside = max(0.0, min(acc + c, highN) - max(acc, lowN));
        sumW += inside;
        sumL += inside * (u_Data[0].x + stepSize * (float(k) + 0.5));
        acc += c;
    }
    float logL = sumL / max(sumW, 1e-6);
    float target = clamp(u_Data[2].x - logL, u_Data[2].y, u_Data[2].z);
    float logE = target;
    if (prev.b > 0.5 && u_Data[3].w < 0.5)
    {
        float tau = target > prev.r ? u_Data[3].y : u_Data[3].z;
        logE = prev.r + (target - prev.r) * (1.0 - exp(-u_Data[3].x / max(tau, 1e-3)));
    }
    FragColor = vec4(logE, logL, 1.0, 1.0);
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
        m_logLumShader = renderer.CreateShader(MakeShader(backend, HlslLogLum, GlslLogLum, "Exposure Log Luminance"));
        m_histogramShader = renderer.CreateShader(MakeShader(backend, HlslHistogram, GlslHistogram, "Exposure Histogram"));
        m_adaptShader = renderer.CreateShader(MakeShader(backend, HlslAdapt, GlslAdapt, "Exposure Adaptation"));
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

        // Pozlama ölçümü: 1/16 ışıklılık, 64 kutulu histogram, iki 1×1 değer (biri okunurken öteki yazılır).
        RenderTargetDescription lum{};
        lum.width = std::max(1u, width / 16);
        lum.height = std::max(1u, height / 16);
        lum.format = TextureFormat::RGBA32F;
        lum.debugName = "Exposure LogLum";
        m_logLum = m_renderer->CreateRenderTarget(lum);
        RenderTargetDescription hist{};
        hist.width = 64;
        hist.height = 1;
        hist.format = TextureFormat::RGBA32F;
        hist.debugName = "Exposure Histogram";
        m_histogram = m_renderer->CreateRenderTarget(hist);
        if (!m_exposure[0])
        {
            for (int k = 0; k < 2; ++k)
            {
                RenderTargetDescription e{};
                e.width = 1;
                e.height = 1;
                e.format = TextureFormat::RGBA32F;
                e.debugName = "Exposure Value";
                m_exposure[k] = m_renderer->CreateRenderTarget(e);
            }
            m_exposureReset = true;
        }
    }

    std::shared_ptr<RenderTarget> PostProcessChain::Exposure(const PostProcessSettings& settings) const
    {
        return settings.autoExposure && !m_exposureReset ? m_exposure[m_exposureIndex] : nullptr;
    }

    void PostProcessChain::Shutdown()
    {
        m_bloomLevels.clear();
        m_sceneResolved.reset();
        m_scene.reset();
        m_downsampleShader.reset();
        m_upsampleShader.reset();
        m_compositeShader.reset();
        m_logLumShader.reset();
        m_histogramShader.reset();
        m_adaptShader.reset();
        m_logLum.reset();
        m_histogram.reset();
        m_exposure[0].reset();
        m_exposure[1].reset();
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

        // Otomatik pozlama: bu karenin sahnesinden ölç, bir sonraki karenin ön pozlamasını yaz.
        if (settings.autoExposure && m_logLum)
        {
            const bool usedTexture = !m_exposureReset;
            const auto& current = m_exposure[m_exposureIndex];
            const auto& next = m_exposure[1 - m_exposureIndex];
            const auto& srcDesc = source->GetDescription();
            FullscreenPass lum;
            lum.shader = m_logLumShader;
            lum.inputs[0] = source;
            lum.inputs[1] = current;
            SetVec4(lum.constants, 0, 1.0f / srcDesc.width, 1.0f / srcDesc.height, 0.0f, 0.0f);
            SetVec4(lum.constants, 1, usedTexture ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
            m_renderer->BeginRenderPass(m_logLum, nullptr, false);
            m_renderer->DrawFullscreen(lum);

            const auto& lumDesc = m_logLum->GetDescription();
            FullscreenPass hist;
            hist.shader = m_histogramShader;
            hist.inputs[0] = m_logLum;
            SetVec4(hist.constants, 0, float(lumDesc.width), float(lumDesc.height), settings.exposureCenterWeighted ? 1.0f : 0.0f,
                std::max(settings.exposureCenterSigma, 0.01f));
            SetVec4(hist.constants, 1, settings.exposureMinLog2, settings.exposureMaxLog2, 0.0f, 0.0f);
            m_renderer->BeginRenderPass(m_histogram, nullptr, false);
            m_renderer->DrawFullscreen(hist);

            FullscreenPass adapt;
            adapt.shader = m_adaptShader;
            adapt.inputs[0] = m_histogram;
            adapt.inputs[1] = current;
            SetVec4(adapt.constants, 0, settings.exposureMinLog2, settings.exposureMaxLog2, 0.0f, 0.0f);
            SetVec4(adapt.constants, 1, settings.exposureLowPercent, settings.exposureHighPercent, 0.0f, 0.0f);
            SetVec4(adapt.constants, 2, std::log2(std::max(settings.exposureKey, 1e-6f)), settings.exposureMinEV, settings.exposureMaxEV, 0.0f);
            SetVec4(adapt.constants, 3, std::max(settings.deltaTime, 0.0f), settings.adaptationBrighten, settings.adaptationDarken,
                usedTexture ? 0.0f : 1.0f);
            m_renderer->BeginRenderPass(next, nullptr, false);
            m_renderer->DrawFullscreen(adapt);
            m_exposureIndex = 1 - m_exposureIndex;
            m_exposureReset = false;
        }
        else
        {
            m_exposureReset = true;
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

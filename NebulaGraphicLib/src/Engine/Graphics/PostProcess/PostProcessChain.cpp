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
        //   3 : (birleştirme) x = enerji korunumlu bloom (1/0), y = bloom kademe sayısı, z = skotopik görme (1/0),
        //       w = ışıklılık ölçeği s (cd/m² / sahne birimi)
        //   4 : (birleştirme) x = pozlama dokusu bağlı (t2), y = bloom karışım oranı

        // ---------------- HLSL ----------------
        const char* HlslCommon = R"hlsl(
cbuffer PostData : register(b0) { float4 d[16]; };
Texture2D    t0 : register(t0);
Texture2D    t1 : register(t1);
Texture2D    t2 : register(t2);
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

// Sonlu giriş: NaN → 0, ±∞ ve fp16 taşması → [0, 65504] (yarım duyarlığın en büyük sonlu değeri). Tek bir sonsuz
// teksel çift doğrusal süzgeçte NaN'a (∞ · 0), Karis ağırlığında da NaN'a döner ve bulanıklıkla kare biçiminde yayılır.
// D3D'de min/max NaN olmayan işleneni döndürür (IEEE 754-2008 minNum/maxNum). Unreal Engine bloom kurulumundaki kırpma.
float3 Finite(float3 c) { return min(max(c, 0.0f), 65504.0f); }
float3 Sample0(float2 uv) { return Finite(t0.SampleLevel(s0, uv, 0).rgb); }
float3 Sample1(float2 uv) { return Finite(t1.SampleLevel(s0, uv, 0).rgb); }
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

// AgX (Sobotka 2022), polinom sigmoid: Wrensch 2023. Girdi doğrusal Rec.709, çıktı doğrusal (ekran kodu 2,2 ile açılır).
float3 AgxContrast(float3 x)
{
    float3 x2 = x * x, x4 = x2 * x2;
    return 15.5f * x4 * x2 - 40.14f * x4 * x + 31.96f * x4 - 6.868f * x2 * x + 0.4298f * x2 + 0.1191f * x - 0.00232f;
}
float3 AgX(float3 c)
{
    const float3x3 inset = float3x3(0.842479062253094f, 0.0423282422610123f, 0.0423756549057051f,
                                    0.0784335999999992f, 0.878468636469772f, 0.0784336f,
                                    0.0792237451477643f, 0.0791661274605434f, 0.879142973793104f);
    const float3x3 outset = float3x3(1.19687900512017f, -0.0528968517574562f, -0.0529716355144438f,
                                     -0.0980208811401368f, 1.15190312990417f, -0.0980434501171241f,
                                     -0.0990297440797205f, -0.0989611768448433f, 1.15107367264116f);
    const float minEv = -12.47393f, maxEv = 4.026069f;
    float3 v = mul(max(c, 0.0f), inset);
    v = clamp(log2(max(v, 1e-10f)), minEv, maxEv);
    v = (v - minEv) / (maxEv - minEv);
    v = mul(AgxContrast(v), outset);
    return pow(saturate(v), 2.2f);
}

float3 PbrNeutral(float3 color) // Khronos PBR Neutral (Lalish 2024)
{
    const float startCompression = 0.8f - 0.04f, desaturation = 0.15f;
    float x = min(color.r, min(color.g, color.b));
    float offset = x < 0.08f ? x - 6.25f * x * x : 0.04f;
    color -= offset;
    float peak = max(color.r, max(color.g, color.b));
    if (peak < startCompression) return color;
    const float d = 1.0f - startCompression;
    float newPeak = 1.0f - d * d / (peak + d - startCompression);
    color *= newPeak / peak;
    float g = 1.0f - 1.0f / (desaturation * (peak - newPeak) + 1.0f);
    return lerp(color, newPeak.xxx, g);
}

// Skotopik görme (Krawczyk ve ark. 2005 §4.2): çubuk tepkisi V (Larson ve ark. 1997, denk. 3), karışım
// σ = 0,4/(0,4 + Y), Y fotopik ışıklılık (cd/m²); mavi kayma rengi (1,05; 0,97; 1,27).
float3 Scotopic(float3 c, float luminanceCdm2)
{
    float X = dot(c, float3(0.4124f, 0.3576f, 0.1805f));
    float Y = dot(c, float3(0.2126f, 0.7152f, 0.0722f));
    float Z = dot(c, float3(0.0193f, 0.1192f, 0.9505f));
    float V = max(Y * (1.33f * (1.0f + (Y + Z) / max(X, 1e-8f)) - 1.68f), 0.0f);
    float sigma = 0.4f / (0.4f + max(luminanceCdm2, 0.0f));
    return c * (1.0f - sigma) + sigma * V * float3(1.05f, 0.97f, 1.27f);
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
    if (d[2].w > 0.5f)
    {
        float3 bloom = Tent1(i.UV, d[0].xy * d[0].z);
        if (d[3].x > 0.5f) hdr = lerp(hdr, bloom / max(d[3].y, 1.0f), d[4].y);   // enerji korunumlu
        else hdr += bloom * d[2].x;
    }
    if (d[3].z > 0.5f && d[4].x > 0.5f)
    {
        // Fiziksel ışıklılık: ön pozlamalı değer / E · s.
        float e = exp2(t2.Load(int3(0, 0, 0)).r);
        hdr = Scotopic(hdr, Luma(hdr) / max(e, 1e-30f) * d[3].w);
    }
    hdr *= d[2].y;

    int toneMapper = (int)(d[2].z + 0.5f);
    float3 ldr;
    if (toneMapper == 4)      ldr = PbrNeutral(hdr);
    else if (toneMapper == 3) ldr = AgX(hdr);
    else if (toneMapper == 2) ldr = AcesFitted(hdr);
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
    float key = d[2].x;
    int mode = (int)(d[4].x + 0.5f);
    if (mode == 2)
    {
        // Göz: uyum anahtarı Krawczyk ve ark. 2005 denk. 11 (L̄ cd/m²).
        float lw = exp2(logL + d[4].y);
        key = log2(max(1.03f - 2.0f / (2.0f + log10(lw + 1.0f)), 0.02f));
    }
    float target = mode >= 3 ? d[4].z : clamp(key - logL, d[2].y, d[2].z);
    float logE = target;
    if (prev.b > 0.5f && d[3].w < 0.5f && mode != 3)
    {
        float tau = target > prev.r ? d[3].y : d[3].z;
        logE = prev.r + (target - prev.r) * (1.0f - exp(-d[3].x / max(tau, 1e-3f)));
    }
    return float4(logE, logL, 1, 1);
}
)hlsl";


        // ---- Göz parlaması (Spencer, Shirley, Zimmerman & Greenberg 1995, "Physically-Based Glare Effects for Digital
        // Images", SIGGRAPH '95, §3) ----
        // Gözün nokta yayılım işlevi (fotopik, θ derece, birim katı açı başına):
        //   P(θ) = 0,384 f₀ + 0,478 f₁ + 0,138 f₂,  f₀ = 2,61·10⁶ e^{−(θ/0,02)²}, f₁ = 20,91/(θ+0,02)³, f₂ = 72,37/(θ+0,02)²;
        //   her fᵢ katı açı (sr) üzerinde birim integralli. f₀ odaktaki görüntünün kendisidir (ekran zaten gösterir).
        // Ekrandaki görüntüye gözün kendisi zaten bu çekirdeği uygular; eksik olan, ekranın gösteremediği parlaklığın
        // (beyaz noktanın üstü) saçılımıdır (Spencer ve ark. 1995 §1, §4). Bu yüzden yalnız fazla ışık
        // F = c·max(0, 1 − W/max(c)) saçılır: glare(x) = Σₛ Fₛ Ωₛ [0,478 f₁(θ) + 0,138 f₂(θ)], toplam 1/8 çözünürlükte tam
        // (kesmesiz) toplam; kaynak kendi hücresinde (θ < r_c) hücre ortalamasıyla (CDF/Ω) alınır. f₂ ~θ⁻² olduğundan
        // integrali θ_max ≈ 74°'de 1'e varır; ötesi alınmaz (normalize çekirdek).
        //   1) GlareExcess: 1/8 çözünürlük, her texel 8×8 pikselinin fazla ışık ortalaması.
        //   2) GlareTiles: 8×8 fazla-ışık texeli başına en büyük değer (boş döşemeler atlanır; sonuç değişmez).
        //   3) Glare: 1/4 çözünürlük, bütün dolu döşemelerin texellerinden toplam.
        //   4) GlareAdd: çift doğrusal büyütülüp sahneye eklemeli karışımla eklenir (ton eşlemeden önce).
        const char* HlslGlareExcess = R"hlsl(
float4 PSMain(VSOutput i) : SV_TARGET
{
    int2 size = int2(d[0].xy);
    float white = d[0].z;
    int b = (int)d[0].w;                       // blok boyu (2: yarım çözünürlük; 4: yarımdan 1/8'e, eşik yok)
    int2 base = int2(i.Position.xy) * b;
    float3 sum = float3(0, 0, 0);
    [loop] for (int y = 0; y < b; ++y)
        [loop] for (int x = 0; x < b; ++x)
        {
            float3 c = t0.Load(int3(min(base + int2(x, y), size - 1), 0)).rgb;
            float m = max(c.r, max(c.g, c.b));
            if (white <= 0.0f) sum += c;
            else if (m > white) sum += c * (1.0f - white / m);
        }
    return float4(sum / float(b * b), 1.0f);
}
)hlsl";

        const char* HlslGlareTiles = R"hlsl(
float4 PSMain(VSOutput i) : SV_TARGET
{
    int2 size = int2(d[0].xy);
    int2 base = int2(i.Position.xy) * 8;
    float m = 0.0f;
    [loop] for (int y = 0; y < 8; ++y)
        [loop] for (int x = 0; x < 8; ++x)
        {
            int2 p = base + int2(x, y);
            if (p.x < size.x && p.y < size.y) m = max(m, Luma(t0.Load(int3(p, 0)).rgb));
        }
    return float4(m, 0, 0, 1);
}
)hlsl";

        const char* HlslGlare = R"hlsl(
// Spencer ve ark. 1995: f₁, f₂ (θ derece) ve kesik integralleri (CDF, θ ≤ R).
static const float GA = 0.02f;
float GlareP(float t) { float u = t + GA; return 0.478f * 20.91f / (u * u * u) + (t < d[2].y ? 0.138f * 72.37f / (u * u) : 0.0f); }
float GlareCdf(float r)
{
    float u = r + GA;
    float c1 = 0.040022f * (25.0f - 1.0f / u + GA / (2.0f * u * u));
    float c2 = 0.13852f * (log(u / GA) + GA / u - 1.0f);
    return 0.478f * c1 + 0.138f * min(c2, 1.0f);
}
float3 GlareDir(float2 t) { return normalize(float3(t, 1.0f)); }

float4 PSMain(VSOutput i) : SV_TARGET
{
    int2 src = int2(d[0].xy), tiles = int2(d[0].zw);
    float2 tanHalf = d[1].xy;
    float2 cell = 2.0f * tanHalf / float2(src);           // bir kaynak texelinin teğet düzlemdeki boyu
    float3 v = GlareDir((i.UV * 2.0f - 1.0f) * tanHalf);
    float3 sum = float3(0, 0, 0);
    [loop] for (int ty = 0; ty < tiles.y; ++ty)
        [loop] for (int tx = 0; tx < tiles.x; ++tx)
        {
            if (t1.Load(int3(tx, ty, 0)).r <= 0.0f) continue;
            [loop] for (int y = 0; y < 8; ++y)
                [loop] for (int x = 0; x < 8; ++x)
                {
                    int2 p = int2(tx, ty) * 8 + int2(x, y);
                    if (p.x >= src.x || p.y >= src.y) continue;
                    float3 f = t0.Load(int3(p, 0)).rgb;
                    if (max(f.r, max(f.g, f.b)) <= 0.0f) continue;
                    float2 t = ((float2(p) + 0.5f) / float2(src) * 2.0f - 1.0f) * tanHalf;
                    float q = 1.0f + dot(t, t);
                    float omega = cell.x * cell.y / (q * sqrt(q));  // texelin katı açısı (sr)
                    float theta = degrees(acos(clamp(dot(v, GlareDir(t)), -1.0f, 1.0f)));
                    float rc = degrees(sqrt(omega / 3.14159265f));  // eşit alanlı hücre yarıçapı
                    float w = theta < rc ? GlareCdf(rc) : omega * GlareP(theta);
                    sum += f * w * smoothstep(d[2].z, d[2].w, theta);   // uzak kısım; yakın kısım tam çözünürlükte (GlareAdd)
                }
        }
    return float4(sum, 1.0f);
}
)hlsl";

        // Yakın kısım (θ < θ_b): yarım çözünürlüklü fazla ışıktan (t1) tam çözünürlükte, ağırlık s(θ) = 1 − smoothstep(θ_a, θ_b)
        // (uzak geçişin ağırlığıyla toplamı 1: dikiş yok); yalnız çevresindeki döşemelerde (t2) fazla ışık olan piksellerde.
        const char* HlslGlareAdd = R"hlsl(
static const float GA = 0.02f;
float GlareP(float t) { float u = t + GA; return 0.478f * 20.91f / (u * u * u) + 0.138f * 72.37f / (u * u); }
float GlareCdf(float r)
{
    float u = r + GA;
    return 0.478f * 0.040022f * (25.0f - 1.0f / u + GA / (2.0f * u * u)) + 0.138f * 0.13852f * (log(u / GA) + GA / u - 1.0f);
}
float4 PSMain(VSOutput i) : SV_TARGET
{
    float3 sum = Sample0(i.UV);
    int2 hs = int2(d[0].xy), tiles = int2(d[0].zw);
    float2 tanHalf = d[1].xy;
    int R = (int)d[1].z;
    int2 p0 = int2(i.UV * float2(hs));
    int2 tl = max((p0 - R) / 32, int2(0, 0)), th = min((p0 + R) / 32, tiles - 1);   // yarım texel → döşeme (4 × 8)
    bool any = false;
    [loop] for (int ty = tl.y; ty <= th.y; ++ty)
        [loop] for (int tx = tl.x; tx <= th.x; ++tx) any = any || t2.Load(int3(tx, ty, 0)).r > 0.0f;
    if (!any) return float4(sum, 1.0f);
    float2 cell = 2.0f * tanHalf / float2(hs);
    float3 v = normalize(float3((i.UV * 2.0f - 1.0f) * tanHalf, 1.0f));
    [loop] for (int y = -R; y <= R; ++y)
        [loop] for (int x = -R; x <= R; ++x)
        {
            int2 p = p0 + int2(x, y);
            if (p.x < 0 || p.y < 0 || p.x >= hs.x || p.y >= hs.y) continue;
            float3 f = t1.Load(int3(p, 0)).rgb;
            if (max(f.r, max(f.g, f.b)) <= 0.0f) continue;
            float2 t = ((float2(p) + 0.5f) / float2(hs) * 2.0f - 1.0f) * tanHalf;
            float q = 1.0f + dot(t, t);
            float omega = cell.x * cell.y / (q * sqrt(q));
            float theta = degrees(acos(clamp(dot(v, normalize(float3(t, 1.0f))), -1.0f, 1.0f)));
            float rc = degrees(sqrt(omega / 3.14159265f));
            float w = theta < rc ? GlareCdf(rc) : omega * GlareP(theta);
            sum += f * w * (1.0f - smoothstep(d[2].z, d[2].w, theta));
        }
    return float4(sum, 1.0f);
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
uniform sampler2D u_Tex2;
// Sonlu giriş (HLSL Finite ile aynı): NaN → 0, ∞ → 65504 (GLSL'de min/max NaN davranışı tanımsız: isnan ile).
vec3 Finite(vec3 c) { c = mix(c, vec3(0.0), isnan(c)); return clamp(c, 0.0, 65504.0); }
vec3 Sample0(vec2 uv) { return Finite(textureLod(u_Tex0, uv, 0.0).rgb); }
vec3 Sample1(vec2 uv) { return Finite(textureLod(u_Tex1, uv, 0.0).rgb); }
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
    float key = u_Data[2].x;
    int mode = int(u_Data[4].x + 0.5);
    if (mode == 2)
    {
        float lw = exp2(logL + u_Data[4].y);
        key = log2(max(1.03 - 2.0 / (2.0 + log(lw + 1.0) / log(10.0)), 0.02));
    }
    float target = mode >= 3 ? u_Data[4].z : clamp(key - logL, u_Data[2].y, u_Data[2].z);
    float logE = target;
    if (prev.b > 0.5 && u_Data[3].w < 0.5 && mode != 3)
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

vec3 AgxContrast(vec3 x)
{
    vec3 x2 = x * x, x4 = x2 * x2;
    return 15.5 * x4 * x2 - 40.14 * x4 * x + 31.96 * x4 - 6.868 * x2 * x + 0.4298 * x2 + 0.1191 * x - 0.00232;
}
vec3 AgX(vec3 c)
{
    // GLSL mat3 sütun ana: HLSL'deki satır vektörü × matris ile aynı sonuç.
    const mat3 inset = mat3(0.842479062253094, 0.0423282422610123, 0.0423756549057051,
                            0.0784335999999992, 0.878468636469772, 0.0784336,
                            0.0792237451477643, 0.0791661274605434, 0.879142973793104);
    const mat3 outset = mat3(1.19687900512017, -0.0528968517574562, -0.0529716355144438,
                             -0.0980208811401368, 1.15190312990417, -0.0980434501171241,
                             -0.0990297440797205, -0.0989611768448433, 1.15107367264116);
    const float minEv = -12.47393, maxEv = 4.026069;
    vec3 v = inset * max(c, vec3(0.0));
    v = clamp(log2(max(v, vec3(1e-10))), minEv, maxEv);
    v = (v - minEv) / (maxEv - minEv);
    v = outset * AgxContrast(v);
    return pow(clamp(v, 0.0, 1.0), vec3(2.2));
}

vec3 PbrNeutral(vec3 color)
{
    const float startCompression = 0.8 - 0.04, desaturation = 0.15;
    float x = min(color.r, min(color.g, color.b));
    float offset = x < 0.08 ? x - 6.25 * x * x : 0.04;
    color -= offset;
    float peak = max(color.r, max(color.g, color.b));
    if (peak < startCompression) return color;
    const float d = 1.0 - startCompression;
    float newPeak = 1.0 - d * d / (peak + d - startCompression);
    color *= newPeak / peak;
    float g = 1.0 - 1.0 / (desaturation * (peak - newPeak) + 1.0);
    return mix(color, vec3(newPeak), g);
}

vec3 Scotopic(vec3 c, float luminanceCdm2)
{
    float X = dot(c, vec3(0.4124, 0.3576, 0.1805));
    float Y = dot(c, vec3(0.2126, 0.7152, 0.0722));
    float Z = dot(c, vec3(0.0193, 0.1192, 0.9505));
    float V = max(Y * (1.33 * (1.0 + (Y + Z) / max(X, 1e-8)) - 1.68), 0.0);
    float sigma = 0.4 / (0.4 + max(luminanceCdm2, 0.0));
    return c * (1.0 - sigma) + sigma * V * vec3(1.05, 0.97, 1.27);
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
    if (u_Data[2].w > 0.5)
    {
        vec3 bloom = Tent1(v_UV, u_Data[0].xy * u_Data[0].z);
        if (u_Data[3].x > 0.5) hdr = mix(hdr, bloom / max(u_Data[3].y, 1.0), u_Data[4].y);
        else hdr += bloom * u_Data[2].x;
    }
    if (u_Data[3].z > 0.5 && u_Data[4].x > 0.5)
    {
        float e = exp2(texelFetch(u_Tex2, ivec2(0, 0), 0).r);
        hdr = Scotopic(hdr, Luma(hdr) / max(e, 1e-30) * u_Data[3].w);
    }
    hdr *= u_Data[2].y;

    int toneMapper = int(u_Data[2].z + 0.5);
    vec3 ldr;
    if (toneMapper == 4)      ldr = PbrNeutral(hdr);
    else if (toneMapper == 3) ldr = AgX(hdr);
    else if (toneMapper == 2) ldr = AcesFitted(hdr);
    else if (toneMapper == 1) ldr = ReinhardLuminance(hdr);
    else                      ldr = clamp(hdr, 0.0, 1.0);
    FragColor = vec4(LinearToSrgb(ldr), 1.0);
}
)glsl";

        const char* GlslGlareExcess = R"glsl(
void main()
{
    ivec2 size = ivec2(u_Data[0].xy);
    float white = u_Data[0].z;
    int b = int(u_Data[0].w);
    ivec2 base = ivec2(gl_FragCoord.xy) * b;
    vec3 sum = vec3(0.0);
    for (int y = 0; y < b; ++y)
        for (int x = 0; x < b; ++x)
        {
            vec3 c = texelFetch(u_Tex0, min(base + ivec2(x, y), size - 1), 0).rgb;
            float m = max(c.r, max(c.g, c.b));
            if (white <= 0.0) sum += c;
            else if (m > white) sum += c * (1.0 - white / m);
        }
    FragColor = vec4(sum / float(b * b), 1.0);
}
)glsl";

        const char* GlslGlareTiles = R"glsl(
void main()
{
    ivec2 size = ivec2(u_Data[0].xy);
    ivec2 base = ivec2(gl_FragCoord.xy) * 8;
    float m = 0.0;
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x)
        {
            ivec2 p = base + ivec2(x, y);
            if (p.x < size.x && p.y < size.y) m = max(m, Luma(texelFetch(u_Tex0, p, 0).rgb));
        }
    FragColor = vec4(m, 0.0, 0.0, 1.0);
}
)glsl";

        const char* GlslGlare = R"glsl(
const float GA = 0.02;
float GlareP(float t) { float u = t + GA; return 0.478 * 20.91 / (u * u * u) + (t < u_Data[2].y ? 0.138 * 72.37 / (u * u) : 0.0); }
float GlareCdf(float r)
{
    float u = r + GA;
    float c1 = 0.040022 * (25.0 - 1.0 / u + GA / (2.0 * u * u));
    float c2 = 0.13852 * (log(u / GA) + GA / u - 1.0);
    return 0.478 * c1 + 0.138 * min(c2, 1.0);
}
vec3 GlareDir(vec2 t) { return normalize(vec3(t, 1.0)); }

void main()
{
    ivec2 src = ivec2(u_Data[0].xy), tiles = ivec2(u_Data[0].zw);
    vec2 tanHalf = u_Data[1].xy;
    vec2 cell = 2.0 * tanHalf / vec2(src);
    vec3 v = GlareDir((v_UV * 2.0 - 1.0) * tanHalf);
    vec3 sum = vec3(0.0);
    for (int ty = 0; ty < tiles.y; ++ty)
        for (int tx = 0; tx < tiles.x; ++tx)
        {
            if (texelFetch(u_Tex1, ivec2(tx, ty), 0).r <= 0.0) continue;
            for (int y = 0; y < 8; ++y)
                for (int x = 0; x < 8; ++x)
                {
                    ivec2 p = ivec2(tx, ty) * 8 + ivec2(x, y);
                    if (p.x >= src.x || p.y >= src.y) continue;
                    vec3 f = texelFetch(u_Tex0, p, 0).rgb;
                    if (max(f.r, max(f.g, f.b)) <= 0.0) continue;
                    vec2 t = ((vec2(p) + 0.5) / vec2(src) * 2.0 - 1.0) * tanHalf;
                    float q = 1.0 + dot(t, t);
                    float omega = cell.x * cell.y / (q * sqrt(q));
                    float theta = degrees(acos(clamp(dot(v, GlareDir(t)), -1.0, 1.0)));
                    float rc = degrees(sqrt(omega / 3.14159265));
                    float w = theta < rc ? GlareCdf(rc) : omega * GlareP(theta);
                    sum += f * w * smoothstep(u_Data[2].z, u_Data[2].w, theta);
                }
        }
    FragColor = vec4(sum, 1.0);
}
)glsl";

        const char* GlslGlareAdd = R"glsl(
const float GA = 0.02;
float GlareP(float t) { float u = t + GA; return 0.478* 20.91 / (u * u * u) + 0.138* 72.37 / (u * u); }
float GlareCdf(float r)
{
    float u = r + GA;
    return 0.478* 0.040022* (25.0 - 1.0 / u + GA / (2.0* u * u)) + 0.138* 0.13852* (log(u / GA) + GA / u - 1.0);
}
void main()
{
    vec3 sum = Sample0(v_UV);
    ivec2 hs = ivec2(u_Data[0].xy), tiles = ivec2(u_Data[0].zw);
    vec2 tanHalf = u_Data[1].xy;
    int R = int(u_Data[1].z);
    ivec2 p0 = ivec2(v_UV * vec2(hs));
    ivec2 tl = max((p0 - R) / 32, ivec2(0)), th = min((p0 + R) / 32, tiles - 1);   // yarım texel → döşeme (4 × 8)
    bool any = false;
    for (int ty = tl.y; ty <= th.y; ++ty)
        for (int tx = tl.x; tx <= th.x; ++tx) any = any || texelFetch(u_Tex2, ivec2(tx, ty), 0).r > 0.0;
    if (!any) { FragColor = vec4(sum, 1.0); return; }
    vec2 cell = 2.0* tanHalf / vec2(hs);
    vec3 v = normalize(vec3((v_UV * 2.0 - 1.0) * tanHalf, 1.0));
    for (int y = -R; y <= R; ++y)
        for (int x = -R; x <= R; ++x)
        {
            ivec2 p = p0 + ivec2(x, y);
            if (p.x < 0 || p.y < 0 || p.x >= hs.x || p.y >= hs.y) continue;
            vec3 f = texelFetch(u_Tex1, p, 0).rgb;
            if (max(f.r, max(f.g, f.b)) <= 0.0) continue;
            vec2 t = ((vec2(p) + 0.5) / vec2(hs) * 2.0 - 1.0) * tanHalf;
            float q = 1.0 + dot(t, t);
            float omega = cell.x * cell.y / (q * sqrt(q));
            float theta = degrees(acos(clamp(dot(v, normalize(vec3(t, 1.0))), -1.0, 1.0)));
            float rc = degrees(sqrt(omega / 3.14159265));
            float w = theta < rc ? GlareCdf(rc) : omega * GlareP(theta);
            sum += f * w * (1.0 - smoothstep(u_Data[2].z, u_Data[2].w, theta));
        }
    FragColor = vec4(sum, 1.0);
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

        bool Physical(const PostProcessSettings& s) { return s.sensor != SensorModel::Key && s.luminanceScale > 0.0f; }
        bool ManualCamera(const PostProcessSettings& s) { return Physical(s) && s.sensor == SensorModel::Camera && s.cameraManual; }
        // Pozlama geçişi: otomatik pozlama ya da elle kamera (E bir dokuda tutulur; sahne ön pozlamalıdır).
        bool ExposurePass(const PostProcessSettings& s) { return s.autoExposure || ManualCamera(s); }
    }

    float PostProcessChain::EV100FromLog2E(float log2E, float luminanceScale)
    {
        return std::log2(std::max(luminanceScale, 1e-30f) / 1.2f) - log2E;
    }

    float PostProcessChain::Log2EFromEV100(float ev100, float luminanceScale)
    {
        return std::log2(std::max(luminanceScale, 1e-30f) / 1.2f) - ev100;
    }

    float ToneMapperWhite(ToneMapper t)
    {
        // Çıktının 0,99'a vardığı girdi (eğrilerin tersinden): ACES (Narkowicz) 0,08x² − 0,56x − 0,14 = 0 → 7,24;
        // Reinhard L/(1+L) = 0,99 → 99; AgX üst sınırı 2^4,026 = 16,3; PBR Neutral 1 − d²/(p + d − 0,76) = 0,99 → 6,28.
        switch (t)
        {
        case ToneMapper::None: return 1.0f;
        case ToneMapper::Reinhard: return 99.0f;
        case ToneMapper::AcesFitted: return 7.24f;
        case ToneMapper::AgX: return 16.3f;
        case ToneMapper::PbrNeutral: return 6.28f;
        }
        return 1.0f;
    }

    const char* ToneMapperName(ToneMapper t)
    {
        switch (t)
        {
        case ToneMapper::None: return "none";
        case ToneMapper::Reinhard: return "reinhard";
        case ToneMapper::AcesFitted: return "aces";
        case ToneMapper::AgX: return "agx";
        case ToneMapper::PbrNeutral: return "pbrneutral";
        }
        return "agx";
    }

    const char* SensorModelName(SensorModel s)
    {
        switch (s)
        {
        case SensorModel::Key: return "key";
        case SensorModel::Camera: return "camera";
        case SensorModel::Eye: return "eye";
        }
        return "camera";
    }

    bool ParseToneMapper(const std::string& text, ToneMapper& out)
    {
        for (ToneMapper t : { ToneMapper::None, ToneMapper::Reinhard, ToneMapper::AcesFitted, ToneMapper::AgX, ToneMapper::PbrNeutral })
            if (text == ToneMapperName(t)) { out = t; return true; }
        return false;
    }

    bool ParseSensorModel(const std::string& text, SensorModel& out)
    {
        for (SensorModel s : { SensorModel::Key, SensorModel::Camera, SensorModel::Eye })
            if (text == SensorModelName(s)) { out = s; return true; }
        return false;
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
        m_glareExcessShader = renderer.CreateShader(MakeShader(backend, HlslGlareExcess, GlslGlareExcess, "Glare Excess"));
        m_glareTilesShader = renderer.CreateShader(MakeShader(backend, HlslGlareTiles, GlslGlareTiles, "Glare Tiles"));
        m_glareShader = renderer.CreateShader(MakeShader(backend, HlslGlare, GlslGlare, "Glare (Spencer 1995)"));
        m_glareAddShader = renderer.CreateShader(MakeShader(backend, HlslGlareAdd, GlslGlareAdd, "Glare Add"));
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

        // Göz parlaması hedefleri.
        auto glareTarget = [&](uint32_t w, uint32_t h, const char* name) {
            RenderTargetDescription g{};
            g.width = std::max(1u, w);
            g.height = std::max(1u, h);
            g.format = TextureFormat::RGBA32F;
            g.debugName = name;
            return m_renderer->CreateRenderTarget(g);
        };
        m_glareHalf = glareTarget((width + 1) / 2, (height + 1) / 2, "Glare Excess Half");
        const uint32_t ew = (m_glareHalf->GetDescription().width + 3) / 4, eh = (m_glareHalf->GetDescription().height + 3) / 4;
        m_glareExcess = glareTarget(ew, eh, "Glare Excess");
        m_glareTiles = glareTarget((ew + 7) / 8, (eh + 7) / 8, "Glare Tiles");
        m_glare = glareTarget((width + 3) / 4, (height + 3) / 4, "Glare");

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
        return ExposurePass(settings) && !m_exposureReset ? m_exposure[m_exposureIndex] : nullptr;
    }

    bool PostProcessChain::ReadExposure(float& logE, float& logL) const
    {
        if (m_exposureReset || !m_exposure[m_exposureIndex]) return false;
        std::vector<float> v;
        uint32_t w = 0, h = 0;
        if (!m_renderer->ReadRenderTarget(m_exposure[m_exposureIndex], v, w, h) || v.size() < 4) return false;
        logE = v[0];
        logL = v[1];
        return true;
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
        m_glareExcessShader.reset(); m_glareTilesShader.reset(); m_glareShader.reset(); m_glareAddShader.reset();
        m_glareHalf.reset(); m_glareExcess.reset(); m_glareTiles.reset(); m_glare.reset();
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
        // Sahnenin bu karede çarpıldığı ön pozlama (uyum geçişi öteki dokuya yazar).
        const std::shared_ptr<RenderTarget> exposure = Exposure(settings);
        // 1) MSAA çöz
        std::shared_ptr<RenderTarget> source = m_scene;
        if (m_sampleCount > 1)
        {
            m_renderer->ResolveRenderTarget(m_scene, m_sceneResolved);
            source = m_sceneResolved;
        }

        // Otomatik pozlama: bu karenin sahnesinden (göz parlaması eklenmeden önce) ölç, bir sonraki karenin ön pozlamasını yaz.
        if (ExposurePass(settings) && m_logLum)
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
            // Algılayıcı: anahtar, E sınırları ve uyum zaman sabitleri.
            float key = std::log2(std::max(settings.exposureKey, 1e-6f));
            float minE = settings.exposureMinEV, maxE = settings.exposureMaxEV;
            float brighten = settings.adaptationBrighten, darken = settings.adaptationDarken;
            float mode = 0.0f, manualLogE = 0.0f;
            const float s = settings.luminanceScale;
            if (Physical(settings))
            {
                if (settings.sensor == SensorModel::Camera)
                {
                    // ISO 2720 ölçümü (K = 12,5) + doygunluk tabanlı duyarlık: E = 1/(9,6 L̄) → anahtar 1/9,6.
                    key = std::log2(1.0f / 9.6f);
                    minE = Log2EFromEV100(settings.cameraMaxEV100, s);
                    maxE = Log2EFromEV100(settings.cameraMinEV100, s);
                    brighten = darken = settings.cameraAdaptation;
                    mode = 1.0f;
                    if (settings.cameraManual)
                    {
                        // EV100 = log2(N²/t · 100/S)
                        const float ev100 = std::log2(settings.cameraAperture * settings.cameraAperture / std::max(settings.cameraShutter, 1e-6f)
                            * 100.0f / std::max(settings.cameraIso, 1.0f));
                        manualLogE = Log2EFromEV100(ev100, s);
                        mode = 3.0f;
                    }
                    else if (settings.incidentIlluminance >= 0.0f)
                    {
                        // Gelen ışık ölçümü (ISO 2720): EV100 = log2(E S / C), S = 100, C = 250 (düz alıcı). Karanlıkta
                        // (E = 0, tutulma) kameranın en düşük EV100'ü.
                        const float E = settings.incidentIlluminance;
                        float ev100 = E > 0.0f ? std::log2(E * 100.0f / 250.0f) : settings.cameraMinEV100;
                        ev100 = std::clamp(ev100, settings.cameraMinEV100, settings.cameraMaxEV100);
                        manualLogE = Log2EFromEV100(ev100, s);
                        mode = 4.0f;   // hedef verilir, uyum süresiyle yaklaşılır
                    }
                }
                else
                {
                    minE = Log2EFromEV100(settings.eyeMaxEV100, s);
                    maxE = Log2EFromEV100(settings.eyeMinEV100, s);
                    mode = 2.0f;
                }
            }
            SetVec4(adapt.constants, 2, key, minE, maxE, 0.0f);
            SetVec4(adapt.constants, 3, std::max(settings.deltaTime, 0.0f), brighten, darken, usedTexture ? 0.0f : 1.0f);
            SetVec4(adapt.constants, 4, mode, std::log2(std::max(s, 1e-30f)), manualLogE, 0.0f);
            m_renderer->BeginRenderPass(next, nullptr, false);
            m_renderer->DrawFullscreen(adapt);
            m_exposureIndex = 1 - m_exposureIndex;
            m_exposureReset = false;
        }
        else
        {
            m_exposureReset = true;
        }

        // Göz parlaması: ekran beyazının üstündeki ışığın saçılımı sahneye eklenir (bloomdan önce). Pozlama ölçümü
        // parlamadan önce yapılır: parlama ekran beyazını aşan ışığı parlak pikselden alıp çevreye dağıttığı için ölçüm
        // sonra yapılırsa parlak nesne kırpılmış görünür, göz daha çok açılır, daha çok ışık kırpılır (pozlama sınırına dek
        // kaçan geri besleme; karanlık gökte güneşli araç beyaz bir lekeye dönüşüyordu).
        if (settings.glare && m_glareShader && m_glare && settings.tanHalfFovX > 0.0f && settings.tanHalfFovY > 0.0f)
        {
            const float white = ToneMapperWhite(settings.toneMapper) / std::max(settings.exposure, 1e-6f);
            const auto& sd = source->GetDescription();
            const auto& ed = m_glareExcess->GetDescription();
            const auto& td = m_glareTiles->GetDescription();
            const auto& hd = m_glareHalf->GetDescription();
            FullscreenPass hx;
            hx.shader = m_glareExcessShader;
            hx.inputs[0] = source;
            SetVec4(hx.constants, 0, float(sd.width), float(sd.height), white, 2.0f);
            m_renderer->BeginRenderPass(m_glareHalf, nullptr, false);
            m_renderer->DrawFullscreen(hx);
            FullscreenPass ex;
            ex.shader = m_glareExcessShader;
            ex.inputs[0] = m_glareHalf;
            SetVec4(ex.constants, 0, float(hd.width), float(hd.height), 0.0f, 4.0f);   // eşik yok: yalnız ortalama
            m_renderer->BeginRenderPass(m_glareExcess, nullptr, false);
            m_renderer->DrawFullscreen(ex);
            // Yakın/uzak sınırı: 1/8 hücrenin 2–4 katı (uzak kısım 1/4 çözünürlükte örneklenir; çekirdek orada yavaş değişir).
            const float pixelDeg = 2.0f * std::atan(settings.tanHalfFovY / float(sd.height)) * 57.29578f;
            const float nearA = 16.0f * pixelDeg, nearB = 32.0f * pixelDeg;
            const float nearTexels = std::ceil(32.0f / 2.0f) + 1.0f;
            FullscreenPass tl;
            tl.shader = m_glareTilesShader;
            tl.inputs[0] = m_glareExcess;
            SetVec4(tl.constants, 0, float(ed.width), float(ed.height), 0.0f, 0.0f);
            m_renderer->BeginRenderPass(m_glareTiles, nullptr, false);
            m_renderer->DrawFullscreen(tl);
            FullscreenPass gl;
            gl.shader = m_glareShader;
            gl.inputs[0] = m_glareExcess;
            gl.inputs[1] = m_glareTiles;
            SetVec4(gl.constants, 0, float(ed.width), float(ed.height), float(td.width), float(td.height));
            SetVec4(gl.constants, 1, settings.tanHalfFovX, settings.tanHalfFovY, 0.0f, 0.0f);
            // f₂'nin birim integralli kesim açısı: 0,13852 (ln(1 + θ/a) + a/(θ+a) − 1) = 1.
            SetVec4(gl.constants, 2, 0.0f, 74.19f, nearA, nearB);
            m_renderer->BeginRenderPass(m_glare, nullptr, false);
            m_renderer->DrawFullscreen(gl);
            FullscreenPass add;
            add.shader = m_glareAddShader;
            add.inputs[0] = m_glare;
            add.inputs[1] = m_glareHalf;
            add.inputs[2] = m_glareTiles;
            SetVec4(add.constants, 0, float(hd.width), float(hd.height), float(td.width), float(td.height));
            SetVec4(add.constants, 1, settings.tanHalfFovX, settings.tanHalfFovY, nearTexels, 0.0f);
            SetVec4(add.constants, 2, 0.0f, 0.0f, nearA, nearB);
            add.blend = BlendMode::Additive;
            m_renderer->BeginRenderPass(source, nullptr, false);
            m_renderer->DrawFullscreen(add);
        }

        const size_t levelCount = std::min(m_bloomLevels.size(), static_cast<size_t>(std::max(1, settings.bloomMaxLevels)));
        const bool conserving = settings.bloomEnergyConserving;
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
                // Enerji korunumlu kipte eşik yok (bütün ışık saçılır); Karis ortalaması ilk kademede yine yapılır.
                SetVec4(pass.constants, 1, settings.bloomThreshold, knee, first ? 1.0f : 0.0f, first && !conserving ? 1.0f : 0.0f);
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
        const bool scotopic = Physical(settings) && settings.sensor == SensorModel::Eye && settings.eyeScotopic && exposure;
        SetVec4(composite.constants, 3, conserving ? 1.0f : 0.0f, static_cast<float>(levelCount), scotopic ? 1.0f : 0.0f, settings.luminanceScale);
        SetVec4(composite.constants, 4, exposure ? 1.0f : 0.0f, std::clamp(settings.bloomStrength, 0.0f, 1.0f), 0.0f, 0.0f);
        composite.inputs[2] = exposure;
        m_renderer->BeginRenderPass(output, nullptr, false);
        m_renderer->DrawFullscreen(composite);
    }
}

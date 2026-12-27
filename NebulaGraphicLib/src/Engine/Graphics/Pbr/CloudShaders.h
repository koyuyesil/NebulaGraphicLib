#pragma once

// Kalınlığı olan bulutlar (CloudMode::Layered, Volumetric): örtü haritası nerede ne kadar bulut olduğunu, 3B gürültü biçimini verir.
//
// Yöntem ve kaynaklar:
//  - HACİMSEL: ışın yürütme (Schneider & Vos, "The Real-time Volumetric Cloudscapes of Horizon Zero Dawn", SIGGRAPH 2015): yoğunluk =
//    örtüyle eşiklenen Perlin–Worley gürültüsü, kenarda Worley ile aşındırma. Adımda enerji korunumlu tümlev ve çoklu saçılmanın oktavlarla
//    yaklaştırılması: Hillaire, "Physically Based Sky, Atmosphere and Cloud Rendering in Frostbite", SIGGRAPH 2016 §5.6;
//    Wrenninge, Kulla & Lundqvist 2013, "Oz: The Great and Volumetric". Faz: iki Henyey–Greenstein (1941) lobu. Işığın sönümü Beer–Lambert,
//    güneşe doğru 5 örnek. Pikselden küçük bulutlar: örtü haritasının ortalama donukluğu ve kalın ortamın kapalı çözümü (CloudThickScatter).
//  - KATMANLI (YAKLAŞIK YÖNTEM, kullanıcı onaylı 2026-12-27): aynı yoğunluk alanı 12 iç içe yarı saydam kürede örneklenir, aralarında hacim
//    yoktur. Ucuzdur; yandan ve içinden bakınca katmanlar seçilebilir.
//  - Gölge haritası: kameranın altındaki yer parçasında her noktadan güneşe giden ışının bulut içindeki geçirgenliği (Beer gölge haritası;
//    Hillaire 2016 §5.8). Haritanın dışında ince kabuğun örtüsü.
//  - Basık cisim: kutup ekseni boyunca a/b ölçeklenen uzayda cisim küredir, doğrular doğru kalır; yükseklik hatası h·f < 12 m.
//  - Adım başlangıcı: iç içe eğim gürültüsü (Jimenez 2014, SIGGRAPH), bantlaşmayı ince tanecik yapar.
//
// Hedef düzeni (RGBA32F, tek geçiş): sol [0, cw) × [0, ch) görüntü, sağ [cw, cw + S) × [0, S) gölge haritası (r = geçirgenlik).
// Görüntü: rgb = kameraya gelen bulut ışığı (havadan perspektif dahil), a = tam kısım geçirgenlik × 1023, kesir log2(uzaklık + 1) / 32.

#include "AtmosphereShaders.h"

#include <string>

namespace Nebula::Pbr
{
    constexpr int CloudNoiseSize = 128, CloudNoiseColumns = 16;   // hacim kenarı; atlas: 16 × 8 döşeme, her biri 1 teksel paylı

    // İki dilde ortak: K(i) çizim sabitleri, CLOUD_NOISE(uv), CLOUD_COVER(uv, lod), ATMO_LUT(uv).
    //   0..3 köşe ışınları (w: gövde r0 ekseni xyz, işaret)   4 kamera, w = piksel açısı   5..9 atmosfer   10 güneş yönü, w = sönüm σ (1/m)
    //   11 ışınım, w = gölge haritasının yarı kenarı (m)   12 cw, ch, S, kip   13 yukarı (ölçekli uzay), w = taban   14 e1, w = tavan   15 e2
    inline const char* CloudPassSource()
    {
        return R"cloud(
float3 CloudScale(Atmo A, float3 v) { return v + (A.a / A.b - 1.0) * dot(v, A.pole) * A.pole; }

float2 CloudNoise(float3 p)
{
    p = frac(p) * 128.0;
    float z0 = floor(p.z);
    float row = floor(z0 / 16.0);
    float2 tile = float2(z0 - row * 16.0, row);
    float4 s = CLOUD_NOISE((tile * 130.0 + float2(1.0, 1.0) + p.xy) / float2(2080.0, 1040.0));
    return lerp(s.rb, s.ga, p.z - z0);
}

// Süzgeç genişliğine göre gürültü ayrıntısının payı: pikselden küçük bulutlar tek tek değil ortalama donuklukla çizilir.
float CloudDetail(float fp) { return saturate((450.0 - fp) / 300.0); }

// P: merkeze göre, ölçekli uzayda (m). fp: süzgeç genişliği (m). Yoğunluk 0..1.
float CloudDensity(Atmo A, float3 P, float fp, bool fine)
{
    float r = length(P), bottom = K(13).w, top = K(14).w;
    float x = (r - A.a - bottom) / (top - bottom);
    if (x <= 0.0 || x >= 1.0) return 0.0;
    float3 r0 = float3(K(0).w, K(1).w, K(2).w);
    float3 r1 = cross(A.pole, r0) * K(3).w;
    float3 B = float3(dot(r0, P), dot(r1, P), dot(A.pole, P));
    float3 n = normalize(float3(B.xy, B.z * A.b / A.a));
    float2 uv = float2(atan2(n.y, n.x) / (2.0 * ATMO_PI) + 0.5, 0.5 - asin(clamp(n.z, -1.0, 1.0)) / ATMO_PI);
    float cover = CLOUD_COVER(uv, max(log2(max(fp, 1.0) / 2446.0), 0.0));
    if (cover < 0.005) return 0.0;
    float local = cover * saturate(x / 0.1) * saturate((1.0 - x) / 0.4);
    float smoothDensity = -log(1.0 - min(cover, 0.98)) / (K(10).w * (top - bottom));
    float weight = CloudDetail(fp);
    if (weight <= 0.0) return smoothDensity;
    // Gürültünün dağılımı eşit olasılıklıdır: eşiğin üstünde kalan pay = örtü (%3'ün altındaki örtü tek tek bulut vermez).
    float shape = saturate((CloudNoise(B / 9000.0).x - 1.0 + saturate((local - 0.03) / 0.97)) / 0.2);
    if (fine && shape > 0.0 && fp < 400.0)
        shape = saturate(shape - (1.0 - CloudNoise(B / 1300.0).y) * (1.0 - shape) * 0.6 * saturate(2.0 - fp / 200.0));
    return lerp(smoothDensity, shape, weight);
}

float CloudHg(float mu, float g) { float g2 = g * g; return (1.0 - g2) / (4.0 * ATMO_PI * pow(max(1.0 + g2 - 2.0 * g * mu, 1e-4), 1.5)); }

// Güneşin bulut içinde saçılıp kameraya dönen payı; tau: güneşe doğru optik kalınlık. Çoklu saçılma altı oktavla (a = b = c = 1/2,
// enerji korunumlu: Hillaire 2016 §5.6.2); phase: oktavların faz değerleri (ışın boyunca sabit).
void CloudPhases(float mu, out float phase[6])
{
    float k = 1.0;
    LOOP for (int i = 0; i < 6; ++i) { phase[i] = lerp(CloudHg(mu, 0.8 * k), CloudHg(mu, -0.25 * k), 0.5); k *= 0.5; }
}
float CloudSunScatter(float phase[6], float tau)
{
    float sum = 0.0, k = 1.0;
    LOOP for (int i = 0; i < 6; ++i) { sum += k * phase[i] * exp(-tau * k); k *= 0.5; }
    return sum;
}
// Pikselden küçük, kalın bulut: aynı oktavların yarı sonsuz ortamdaki kapalı tümlevi, Σ faz · μ0 / (μ0 + μ) (Lommel–Seeliger).
float CloudThickScatter(float phase[6], float muSun, float muView)
{
    float sum = 0.0;
    LOOP for (int i = 0; i < 6; ++i) sum += phase[i];
    muSun = max(muSun, 0.0);
    return sum * muSun / (muSun + max(muView, 0.05));
}

float4 CloudShadowTexel(Atmo A, float3 sunS, float2 uv)
{
    float3 n = normalize(K(13).xyz * A.a + (K(14).xyz * (uv.x * 2.0 - 1.0) + K(15).xyz * (uv.y * 2.0 - 1.0)) * K(11).w);
    if (dot(n, sunS) < 0.03) return float4(1.0, 1.0, 1.0, 1.0);
    float3 P0 = n * A.a;
    float bottom = K(13).w, top = K(14).w, tau = 0.0, a0, previous, t;
    AtmoRaySphere(P0, sunS, A.a + bottom, a0, previous);
    LOOP for (int i = 1; i <= 8; ++i)
    {
        AtmoRaySphere(P0, sunS, A.a + lerp(bottom, top, float(i) / 8.0), a0, t);
        tau += CloudDensity(A, P0 + sunS * (0.5 * (previous + t)), 2.0 * K(11).w / K(12).z, false) * (t - previous);
        previous = t;
    }
    float T = exp(-tau * K(10).w);
    return float4(T, T, T, 1.0);
}

float4 CloudPixel(Atmo A, float3 sunS, float3 dir, float2 pixel)
{
    float4 none = float4(0.0, 0.0, 0.0, 1023.0);
    float3 o = CloudScale(A, K(4).xyz - A.c), ds = CloudScale(A, dir);
    float stretch = length(ds);
    float3 d = ds / stretch;
    float bottom = K(13).w, top = K(14).w, sigma = K(10).w;
    float t0, t1, i0, i1, g0, g1;
    if (!AtmoRaySphere(o, d, A.a + top, t0, t1) || t1 <= 0.0) return none;
    bool inner = AtmoRaySphere(o, d, A.a + bottom, i0, i1) && i1 > 0.0;
    bool ground = AtmoRaySphere(o, d, A.a, g0, g1) && g0 > 0.0;
    float mu = dot(dir, A.sunDir), T = 1.0, weight = 0.0, meanS = 0.0;
    float3 sunSum = float3(0.0, 0.0, 0.0);
    float phase[6];
    CloudPhases(mu, phase);
    float ambientSum = 0.0;
    if (K(12).w > 1.5)
    {
        float a0 = max(t0, 0.0), a1 = t1, b0 = 0.0, b1 = 0.0;
        if (inner)
        {
            if (i0 > 0.0) { a1 = i0; if (!ground) { b0 = i1; b1 = t1; } }
            else { if (ground) return none; a0 = i1; }
        }
        // Boşlukta kaba adım; buluta girince bir adım geri dönülüp ince adımla yürünür, 5 boş örnekten sonra kabaya dönülür
        // (Schneider & Vos 2015). Adım uzaklıkla büyür (piksel ayak iziyle orantılı).
        float la = max(a1 - a0, 0.0), total = la + max(b1 - b0, 0.0);
        float jitter = frac(52.9829189 * frac(dot(pixel, float2(0.06711056, 0.00583715))));
        float coarse0 = clamp(total / 24.0, 60.0, 250.0), u = jitter * coarse0 * 0.25;
        int empty = 5;
        LOOP for (int i = 0; i < 128; ++i)
        {
            if (u >= total) break;
            float s = u < la ? a0 + u : b0 + u - la;
            float coarse = max(coarse0, min(0.04 * s, total / 24.0)), fp = max(s * K(4).w, 0.125 * coarse), detail = CloudDetail(fp);
            float h = empty < 5 ? lerp(coarse, 0.25 * coarse, detail) : coarse;
            float3 P = o + d * s;
            float rho = CloudDensity(A, P, fp, empty < 5);
            if (rho > 1e-6)
            {
                if (empty >= 5 && detail > 0.0) { u = max(u - 0.75 * detail * coarse, 0.0); empty = 0; continue; }
                empty = empty >= 5 ? 5 : 0;
                float scatter = 0.0;
                float3 n = normalize(P);
                float layer = exp(-rho * sigma * h), w = T * (1.0 - layer);
                if (detail > 0.0 && w > 0.01)   // katkısı %1'in altındaki örnekte güneş yürüyüşü yok
                {
                    float tau = 0.0, len = 100.0, at = 0.0;
                    LOOP for (int j = 0; j < 5; ++j) { tau += CloudDensity(A, P + sunS * (at + 0.5 * len), len, false) * len; at += len; len *= 2.0; }
                    scatter = CloudSunScatter(phase, tau * sigma);
                }
                else detail = 0.0;
                scatter = lerp(CloudThickScatter(phase, dot(n, sunS), abs(dot(n, d))), scatter, detail);
                float3 q = A.c + P - (1.0 - A.b / A.a) * dot(P, A.pole) * A.pole;
                sunSum += AtmoSunTransmittance(A, q) * (w * scatter);
                ambientSum += w * (0.35 + 0.65 * saturate((length(P) - A.a - bottom) / (top - bottom)));
                weight += w; meanS += w * s;
                T *= layer;
                if (T < 0.01) { T = 0.0; break; }
            }
            else empty = min(empty + 1, 5);
            u += h;
        }
    }
    else
    {
        // Katmanlar: önce kameranın altındakiler (yukarıdan aşağı, ilk kesişim), sonra üstündekiler (aşağıdan yukarı, ikinci kesişim).
        float dh = (top - bottom) / 12.0;
        LOOP for (int i = 0; i < 24; ++i)
        {
            bool down = i < 12;
            float h = bottom + (down ? 11.5 - float(i) : float(i) - 11.5) * dh;
            float c0, c1;
            if (!AtmoRaySphere(o, d, A.a + h, c0, c1)) continue;
            float s = down ? c0 : c1;
            if (s <= 0.0 || (!down && ground)) continue;
            float3 P = o + d * s;
            float slant = 1.0 / max(abs(dot(normalize(P), d)), 0.15);
            // Işının iki katman arasındaki yolu uzadıkça (yataya yakın bakış) ayrıntı yumuşar: katmanlar tek tek seçilmez.
            float fp = max(s * K(4).w, 0.35 * dh * slant);
            float rho = CloudDensity(A, P, fp, true);
            if (rho <= 1e-6) continue;
            float tau = (rho * 0.5 * dh + CloudDensity(A, P + sunS * 600.0, 600.0, false) * 900.0) * sigma;
            float detail = CloudDetail(fp);
            float3 n = normalize(P);
            float scatter = lerp(CloudThickScatter(phase, dot(n, sunS), abs(dot(n, d))), CloudSunScatter(phase, tau), detail);
            float layer = exp(-rho * sigma * dh * slant), w = T * (1.0 - layer);
            float3 q = A.c + P - (1.0 - A.b / A.a) * dot(P, A.pole) * A.pole;
            sunSum += AtmoSunTransmittance(A, q) * (w * scatter);
            ambientSum += w * (0.35 + 0.65 * (h - bottom) / (top - bottom));
            weight += w; meanS += w * s;
            T *= layer;
        }
    }
    if (weight < 0.0005) return none;
    float distance = meanS / weight / stretch;
    // Ortam ışığı: bulutun üstündeki göğün ve altındaki yerin ortalama ışınımı (yarımşar küre).
    float3 at = K(4).xyz + dir * distance, zenith = normalize(at - A.c), Ta;
    float3 sky = AtmoScatter(A, at, zenith, 1e30, Ta);
    float3 bounce = 0.3 / ATMO_PI * max(dot(zenith, A.sunDir), 0.0) * A.sun * AtmoSunTransmittance(A, at);
    float3 light = sunSum * A.sun + ambientSum * 0.5 * (sky + bounce);
    float3 air = AtmoScatter(A, K(4).xyz, dir, distance, Ta);
    light = light * Ta + air * (1.0 - T);
    return float4(light, floor(T * 1023.0 + 0.5) + clamp(log2(distance + 1.0) / 32.0, 0.0, 0.999));
}

float4 CloudMain(float2 pixel, float ndcFlip)
{
    Atmo A = AtmoLoad(K(5), K(6), K(7), K(8), K(9), normalize(K(10).xyz), K(11).rgb);
    float3 sunS = normalize(CloudScale(A, A.sunDir));
    if (pixel.x >= K(12).x)
    {
        if (pixel.y >= K(12).z) return float4(0.0, 0.0, 0.0, 0.0);
        return CloudShadowTexel(A, sunS, float2(pixel.x - K(12).x, pixel.y) / K(12).z);
    }
    if (pixel.y >= K(12).y) return float4(0.0, 0.0, 0.0, 1023.0);
    float2 w = pixel / K(12).xy;
    if (ndcFlip > 0.5) w.y = 1.0 - w.y;
    float3 ray = lerp(lerp(K(0).xyz, K(1).xyz, w.x), lerp(K(2).xyz, K(3).xyz, w.x), w.y);
    return CloudPixel(A, sunS, normalize(ray), pixel);
}
)cloud";
    }

    // Okuma (yüzey ve gökyüzü gölgelendiricisi). CLOUD_LOAD(x, y): hedefin pikseli; CK(i): sabitler
    //   0: cw, ch, S, açık   1: yukarı, w = yarı kenar   2: e1, w = taban   3: e2, w = tavan   4: cw / görüntü eni, ch / görüntü boyu
    inline const char* CloudReadSource()
    {
        return R"cloud(
// Görüntüdeki piksel konumunda, sceneDistance uzaklığındaki yüzeyin önünde kalan bulut: rgb ışık, a geçirgenlik.
float4 CloudInFront(float2 pixel, float sceneDistance)
{
    float2 p = pixel * CK(4).xy - 0.5, base = floor(p), part = p - base;
    float4 sum = float4(0.0, 0.0, 0.0, 0.0);
    LOOP for (int i = 0; i < 4; ++i)
    {
        float2 o = float2(i == 1 || i == 3 ? 1.0 : 0.0, i > 1 ? 1.0 : 0.0);
        float2 q = clamp(base + o, float2(0.0, 0.0), CK(0).xy - 1.0);
        float4 c = CLOUD_LOAD(q.x, q.y);
        float code = floor(c.a), T = code / 1023.0, at = exp2((c.a - code) * 32.0) - 1.0;
        float share = saturate((sceneDistance - at) / clamp(at, 1.0, 1000.0) + 0.5);
        float w = (o.x > 0.5 ? part.x : 1.0 - part.x) * (o.y > 0.5 ? part.y : 1.0 - part.y);
        sum += w * float4(c.rgb * share, lerp(1.0, T, share));
    }
    return sum;
}

#ifdef CLOUD_SHADOW
// p noktasına güneş ışığının buluttan geçen payı. outside: haritanın dışında kullanılacak değer.
float CloudShadowAt(Atmo A, float3 p, float outside)
{
    float3 P = p - A.c;
    P += (A.a / A.b - 1.0) * dot(P, A.pole) * A.pole;
    float3 s = normalize(A.sunDir + (A.a / A.b - 1.0) * dot(A.sunDir, A.pole) * A.pole);
    float r = length(P), h = r - A.a, high = saturate((h - CK(2).w) / (CK(3).w - CK(2).w));
    if (high >= 1.0) return 1.0;
    float3 n = normalize(P - s * (max(h, 0.0) / max(dot(P / r, s), 0.05)));
    float u = dot(n, CK(1).xyz);
    if (u < 0.2) return lerp(outside, 1.0, high);
    float2 q = float2(dot(n, CK(2).xyz), dot(n, CK(3).xyz)) * (A.a / (u * CK(1).w));
    float edge = max(abs(q.x), abs(q.y));
    if (edge >= 1.0) return lerp(outside, 1.0, high);
    float2 t = (q * 0.5 + 0.5) * CK(0).z - 0.5, base = floor(t), part = t - base;
    float2 a = clamp(base, float2(0.0, 0.0), float2(CK(0).z - 1.0, CK(0).z - 1.0)), b = min(a + 1.0, float2(CK(0).z - 1.0, CK(0).z - 1.0));
    float x = CK(0).x;
    float v = lerp(lerp(CLOUD_LOAD(x + a.x, a.y).r, CLOUD_LOAD(x + b.x, a.y).r, part.x), lerp(CLOUD_LOAD(x + a.x, b.y).r, CLOUD_LOAD(x + b.x, b.y).r, part.x), part.y);
    return lerp(lerp(v, outside, smoothstep(0.85, 1.0, edge)), 1.0, high);
}
#endif
)cloud";
    }

    inline const char* CloudGlslPrelude()
    {
        return "#define lerp mix\n#define frac fract\n#define saturate(x) clamp(x, 0.0, 1.0)\n#define atan2 atan\n#define LOOP\n";
    }

    // Yüzey gölgelendiricisindeki //CLOUDREAD satırının yerine okuma işlevleri (gölge haritası dahil).
    inline std::string WithCloudRead(std::string source)
    {
        const std::string mark = "//CLOUDREAD\n";
        const size_t at = source.find(mark);
        if (at != std::string::npos) source.replace(at, mark.size(), std::string("#define CLOUD_SHADOW 1\n") + CloudReadSource());
        return source;
    }

    inline ShaderDescription CreateCloudShader(bool hlsl)
    {
        ShaderDescription d;
        d.usesVertexInput = false;
        d.debugName = hlsl ? "Clouds (HLSL)" : "Clouds (GLSL)";
        if (hlsl)
        {
            d.language = ShaderLanguage::HLSL;
            const std::string common = R"hlsl(
cbuffer DrawData : register(b0) { float4 PassData[16]; };
float4 VSMain(uint id : SV_VertexID) : SV_POSITION
{
    float2 p = float2((id << 1) & 2, id & 2);
    return float4(p * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
}
)hlsl";
            d.vertexSource = common;
            d.fragmentOrPixelSource = common + R"hlsl(
Texture2D AtmoLutTex : register(t3);
Texture2D NoiseTex : register(t4);
Texture2D CoverTex : register(t5);
SamplerState LinearClamp : register(s0);
#define ATMO_LUT(uv) AtmoLutTex.SampleLevel(LinearClamp, uv, 0).rgb
#define CLOUD_NOISE(uv) NoiseTex.SampleLevel(LinearClamp, uv, 0)
#define CLOUD_COVER(uv, lod) CoverTex.SampleLevel(LinearClamp, uv, lod).r
#define K(i) PassData[i]
#define LOOP [loop]
)hlsl" + AtmosphereLibrarySource() + CloudPassSource() + R"hlsl(
float4 PSMain(float4 p : SV_POSITION) : SV_Target { return CloudMain(p.xy, 1.0); }
)hlsl";
        }
        else
        {
            d.language = ShaderLanguage::GLSL;
            d.vertexSource = R"glsl(#version 330 core
void main()
{
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";
            d.fragmentOrPixelSource = std::string("#version 330 core\n") + AtmosphereGlslPrelude() + CloudGlslPrelude() + R"glsl(
layout(location = 0) out vec4 FragColor;
uniform vec4 u_Data[16];
uniform sampler2D u_Tex3;
uniform sampler2D u_Tex4;
uniform sampler2D u_Tex5;
#define ATMO_LUT(uv) textureLod(u_Tex3, uv, 0.0).rgb
#define CLOUD_NOISE(uv) textureLod(u_Tex4, uv, 0.0)
#define CLOUD_COVER(uv, lod) textureLod(u_Tex5, uv, lod).r
#define K(i) u_Data[i]
)glsl" + AtmosphereLibrarySource() + CloudPassSource() + R"glsl(
void main() { FragColor = CloudMain(gl_FragCoord.xy, 0.0); }
)glsl";
        }
        return d;
    }
}

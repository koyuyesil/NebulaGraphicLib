#pragma once

// Havadan perspektif tablosu: kameradan görünen bütün yönler ve derinlikler için atmosferin ışığa katkısı, karede bir kez.
//
// Yöntem: Hillaire 2020, "A Scalable and Production Ready Sky and Atmosphere Rendering Technique", CGF 39(4): saçılma ve
// geçirgenlik kameraya bağlı küçük bir hacimde önceden toplanır, yüzey gölgelendiricisi hacmi okur ("aerial perspective volume");
// ufukta yoğunlaşan enlem ekseni aynı makalenin gökyüzü görünümü tablosundan (sky-view LUT). Tümlev AtmosphereShaders.h
// AtmoScatter ile aynıdır (Nishita 1993 tek saçılma).
//  - Eksenler: Güneş'e göre boylam φ ∈ [0, π] (tek saçılma Güneş düzlemine göre bakışımlıdır), ufuktan ölçülen enlem (yere çarpan
//    ve ufkun üstündeki ışınlar ayrı bölümde: ufuk çizgisi boyunca ara değerleme olmaz), ışının atmosferdeki parçasında derinlik.
//  - Derinlik dilimleri yoğunluğun en yüksek olduğu noktada (yer ya da ışının yere en yakın noktası) sıklaşır (karesel eşleme).
//  - Saklanan: Rayleigh ve Mie toplamlarının ve optik derinliğin yol boyunca ORTALAMASI. Yakın nesnede ortalama, yolun kendi
//    uzunluğuyla çarpılır; faz işlevleri ve e^{−τ} pikselde kesin hesaplanır (Güneş çevresindeki Mie tepesi tabloda yumuşamaz).
//  - Elipsoit: kutup ekseni a/b oranında gerilince küre olur; doğrular ve yol oranları korunur, yalnız yol uzunlukları en çok
//    %0,34 değişir (Dünya basıklığı).
// Boyut: 32 boylam × (32 yer + 64 gök) enlem × 32 derinlik. Tablo gökyüzü geçişini de besler (son dilim: atmosferin tamamı).
// Üç boyutlu tablo iki boyutlu hedefe yan yana dilimler hâlinde yazılır; alt yarı (Rayleigh, τ_R), üst yarı (Mie, τ_M).
//
// Sabitler (AE(0..3)): 0 = kameranın düşeyi (gerilmiş uzayda birim), w = merkeze uzaklık r;  1 = yatayda Güneş yönü, w = açık;
//   2 = (a, ufkun başucu açısı, atmosfer üst sınırının başucu açısı ya da 0, cos θ_güneş);
//   3 = (a/b, kamera yüksekliği h, atmosfer üst sınırı − r, sin θ_güneş).

#include "../RenderCore/Resources.h"
#include "AtmosphereShaders.h"

#include <string>

namespace Nebula::Pbr
{
    constexpr int AerialAzimuths = 32, AerialGroundRows = 32, AerialSkyRows = 64, AerialSlices = 32;
    constexpr uint32_t AerialWidth = AerialAzimuths * AerialSlices, AerialHeight = (AerialGroundRows + AerialSkyRows) * 2;

    // Üretim ve okumanın ortak eşlemeleri (iki dilde; AE makrosu gerekir).
    inline const char* AerialCommonSource()
    {
        return R"aerial(
#define AE_AZ 32.0
#define AE_GROUND 32.0
#define AE_SKY 64.0
#define AE_SLICES 32.0
// Işının atmosferdeki parçası [t0, t1] ve yoğunluk tepesinin bu parçadaki yeri (0–1). Kök farkları kararlı biçimde yazılır.
void AerialSegment(float mu, bool ground, out float t0, out float t1, out float peak)
{
    float r = AE(0).w, a = AE(2).x, h = AE(3).y, dt = AE(3).z;
    float b = r * mu, c = dt * (2.0 * r + dt), q = sqrt(max(c + b * b, 0.0));
    if (dt >= 0.0) { t0 = 0.0; t1 = b > 0.0 ? c / (b + q) : q - b; }
    else { t0 = -c / max(q - b, 1.0); t1 = q - b; }
    peak = 1.0;
    if (ground)
    {
        float g = h * (2.0 * a + h);
        t1 = g / max(sqrt(max(b * b - g, 0.0)) - b, 1e-3);
    }
    else peak = clamp((-b - t0) / max(t1 - t0, 1.0), 0.0, 1.0);
}
float AerialDepth(float w, float p)   // dilim eşlemesi: w → yol oranı
{
    if (w < p) { float x = 1.0 - w / p; return p * (1.0 - x * x); }
    float y = (w - p) / max(1.0 - p, 1e-6);
    return p + (1.0 - p) * y * y;
}
float AerialSlice(float u, float p)   // tersi
{
    if (u < p) return p * (1.0 - sqrt(max(1.0 - u / p, 0.0)));
    return p + (1.0 - p) * sqrt(clamp((u - p) / max(1.0 - p, 1e-6), 0.0, 1.0));
}
)aerial";
    }

    // Yüzey gölgelendiricisi: kameradan d yönünde dist uzaklığa kadar içe saçılan ışınım ve geçirgenlik T (AtmoScatter'ın karşılığı).
    inline const char* AerialReadSource()
    {
        return R"aerial(
float3 AerialRead(Atmo A, float3 d, float dist, out float3 T)
{
    T = float3(1.0, 1.0, 1.0);
    float3 v = d + A.pole * (dot(d, A.pole) * (AE(3).x - 1.0));
    float s = length(v);
    v /= s;
    float mu = clamp(dot(v, AE(0).xyz), -1.0, 1.0), angle = acos(mu), horizon = AE(2).y;
    bool ground = angle > horizon;
    float x = ground ? (angle - horizon) / (ATMO_PI - horizon) : (horizon - angle) / max(horizon - AE(2).z, 1e-4);
    if (x > 1.0) return float3(0.0, 0.0, 0.0);
    float t0, t1, peak, t = min(dist, 1.0e15) * s;
    AerialSegment(mu, ground, t0, t1, peak);
    if (t <= t0) return float3(0.0, 0.0, 0.0);
    float slice = AerialSlice(clamp((t - t0) / max(t1 - t0, 1e-3), 0.0, 1.0), peak) * (AE_SLICES - 1.0);
    float azimuth = acos(clamp(dot(v, AE(1).xyz) / max(sqrt(1.0 - mu * mu), 1e-5), -1.0, 1.0));
    float k = min(floor(slice), AE_SLICES - 2.0), part = slice - k;
    float column = azimuth / ATMO_PI * (AE_AZ - 1.0) + 0.5, row = (ground ? sqrt(x) * (AE_GROUND - 1.0) : sqrt(x) * (AE_SKY - 1.0) + AE_GROUND) + 0.5;
    float2 size = float2(AE_AZ * AE_SLICES, (AE_GROUND + AE_SKY) * 2.0);
    float2 at = float2(column + k * AE_AZ, row) / size, next = at + float2(1.0 / AE_SLICES, 0.0), mie = float2(0.0, 0.5);
    float4 R = lerp(AERIAL_TEX(at), AERIAL_TEX(next), part);
    float4 M = lerp(AERIAL_TEX(at + mie), AERIAL_TEX(next + mie), part);
    float path = ((ground ? min(t, t1 + 1.0e5) : min(t, t1)) - t0) / s;
    T = AtmoExtinction(A, float2(R.w, M.w) * path);
    return AtmoPhase(A, d, R.rgb * path, M.rgb * path);
}
)aerial";
    }

    // Yüzey gölgelendiricisindeki //AERIALREAD satırının yerine okuma işlevleri.
    inline std::string WithAerialRead(std::string source)
    {
        const std::string mark = "//AERIALREAD\n";
        const size_t at = source.find(mark);
        if (at != std::string::npos) source.replace(at, mark.size(), std::string(AerialCommonSource()) + AerialReadSource());
        return source;
    }

    // Tablo geçişi. Çizim sabitleri: 0..3 = AE, 5..9 atmosfer (A0..A4).
    inline ShaderDescription CreateAerialShader(bool hlsl)
    {
        static const std::string body = std::string(AerialCommonSource()) + R"aerial(
float4 AerialMain(float2 pixel)
{
    float2 px = floor(pixel);
    float slice = floor(px.x / AE_AZ), azimuth = (px.x - slice * AE_AZ) / (AE_AZ - 1.0) * ATMO_PI;
    bool mie = px.y >= AE_GROUND + AE_SKY;
    float row = mie ? px.y - (AE_GROUND + AE_SKY) : px.y;
    bool ground = row < AE_GROUND;
    float x = ground ? row / (AE_GROUND - 1.0) : (row - AE_GROUND) / (AE_SKY - 1.0), horizon = AE(2).y;
    float angle = ground ? horizon + x * x * (ATMO_PI - horizon) : horizon - x * x * (horizon - AE(2).z);
    float mu = cos(angle), side = sin(angle);
    // Gerilmiş uzayda, kameranın düşeyi z, yatayda Güneş yönü x: gezegen merkezde a yarıçaplı küre.
    Atmo A = AtmoLoad(K(5), K(6), K(7), K(8), K(9), float3(AE(3).w, 0.0, AE(2).w), float3(1.0, 1.0, 1.0));
    A.c = float3(0.0, 0.0, 0.0); A.b = A.a; A.pole = float3(0.0, 0.0, 1.0);
    float3 o = float3(0.0, 0.0, AE(0).w), d = float3(side * cos(azimuth), side * sin(azimuth), mu);
    float t0, t1, peak;
    AerialSegment(mu, ground, t0, t1, peak);
    float len = max(t1 - t0, 0.0);
    if (slice < 0.5)
    {
        float2 rho = AtmoDensity(A, o + d * t0);
        float3 sun = AtmoSunTransmittance(A, o + d * t0);
        return mie ? float4(sun * rho.y, rho.y) : float4(sun * rho.x, rho.x);
    }
    float2 od = float2(0.0, 0.0);
    float3 sum = float3(0.0, 0.0, 0.0);
    float ua = 0.0;
    int steps = int(slice);   // dilim başına bir orta nokta adımı: tümlev hatası çoğunlukla %0,2, en çok ~%0,7
    for (int i = 0; i < steps; ++i)
    {
        float ub = AerialDepth(float(i + 1) / (AE_SLICES - 1.0), peak), ds = (ub - ua) * len;
        float3 p = o + d * (t0 + 0.5 * (ua + ub) * len);
        float2 rho = AtmoDensity(A, p);
        sum += AtmoExtinction(A, od + rho * (0.5 * ds)) * AtmoSunTransmittance(A, p) * ((mie ? rho.y : rho.x) * ds);
        od += rho * ds;
        ua = ub;
    }
    float total = max(ua * len, 1e-3);
    return float4(sum, mie ? od.y : od.x) / total;
}
)aerial";
        ShaderDescription d;
        d.usesVertexInput = false;
        d.debugName = hlsl ? "Aerial Perspective (HLSL)" : "Aerial Perspective (GLSL)";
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
SamplerState LinearClamp : register(s0);
#define ATMO_LUT(uv) AtmoLutTex.SampleLevel(LinearClamp, uv, 0).rgb
#define K(i) PassData[i]
#define AE(i) PassData[i]
)hlsl" + AtmosphereLibrarySource() + body + "float4 PSMain(float4 p : SV_POSITION) : SV_Target { return AerialMain(p.xy); }\n";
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
            d.fragmentOrPixelSource = std::string("#version 330 core\n") + AtmosphereGlslPrelude() + R"glsl(
layout(location = 0) out vec4 FragColor;
uniform vec4 u_Data[16];
uniform sampler2D u_Tex3;
#define ATMO_LUT(uv) textureLod(u_Tex3, uv, 0.0).rgb
#define K(i) u_Data[i]
#define AE(i) u_Data[i]
)glsl" + AtmosphereLibrarySource() + body + "void main() { FragColor = AerialMain(gl_FragCoord.xy); }\n";
        }
        return d;
    }
}

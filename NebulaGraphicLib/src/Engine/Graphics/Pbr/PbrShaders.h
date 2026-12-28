#pragma once

// Fiziksel tabanlı (PBR) yüzey shader'ı ve gölge haritası derinlik shader'ı. HLSL ve GLSL sürümleri aynı hesabı yapar.
//
// Yöntemler ve kaynaklar:
//  - Malzeme modeli: glTF 2.0 metal-pürüzlülük (Khronos, glTF 2.0 Spec., Ek B "BRDF Implementation").
//  - Aynasal BRDF: Cook-Torrance mikro yüzey modeli (Cook & Torrance 1982):
//      D: GGX / Trowbridge-Reitz dağılımı (Walter ve ark. 2007), α = pürüzlülük² (Burley 2012)
//      V: yükseklik bağıntılı Smith görünürlük terimi (Heitz 2014, "Understanding the Masking-Shadowing Function")
//      F: Schlick Fresnel yaklaşımı (Schlick 1994) — glTF belirtiminin kendi tanımıdır.
//  - Yayınık: Lambert, enerji (1 − F)(1 − metallik) ile bölüşülür (glTF Ek B).
//  - Nokta ışık zayıflaması: ters kare yasası + menzil penceresi (Karis 2013, "Real Shading in Unreal Engine 4").
//  - Gölge: gölge haritası (Williams 1978), karşılaştırmalı donanım süzgeci + 3×3 yüzde-yakın süzgeç (PCF,
//    Reeves ve ark. 1987; Real-Time Rendering 4. bs. §7.5). Kendi kendini gölgeleme için normal ofseti
//    (Holbert 2011) ve eğime bağlı derinlik ofseti.
//  - Normal haritası: türevlerden piksel başına kotanjant çerçevesi (Schüler 2006, ShaderX5 "Normal Mapping without
//    Precomputed Tangents"); köşe teğeti gerekmez.
//  - UV'siz mesh'ler: üç düzlemli izdüşüm (Geiss, GPU Gems 3 böl. 1), normal haritası için "whiteout" karışımı
//    (Golus 2017). Nesne uzayında yapılır: nesne hareket edince doku kaymaz.
//  - Sis: üstel sis f = e^(−ρ d) (Real-Time Rendering 4. bs. §14.4).
//  - Atmosfer (f[40].w = 1): güneş ışığı yüzeye inerken atmosferden geçer (T_güneş; gezegen keserse 0) ve kameraya
//    gelirken havadan perspektif L·T + L_in uygulanır (AtmosphereShaders.h; Nishita 1993, O'Neil 2005).
//  - Ön pozlama (f[45].x = 1): çıktı, otomatik pozlamanın E değeriyle çarpılır (t10 / u_Exposure, r = log2 E;
//    Lagarde & de Rousiers 2014 §5.1). Böylece çok sönük ışıklar (gece şehirleri) HDR hedefte duyarlık kaybetmez.
//
// YAKLAŞIK YÖNTEM (kullanıcı onaylı): dolaylı (ortam) ışık, gökyüzü ve zemin renkleri arasında yarıküre ortam ışığıyla
// verilir (Real-Time Rendering 4. bs. §10.3 "Hemisphere lighting"); ortam aynasal terimi için önceden integrali
// alınmış BRDF'nin analitik yaklaşımı (Karis 2014, "Physically Based Shading on Mobile") kullanılır.
// Atmosferli sahnede bunun yerini ortam yoklaması alır (EnvironmentProbe.h): yayınık SH9 ışınım, aynasal GGX süzülmüş harita.
// Nesneler arası yansıma ve küresel aydınlatma yoktur.
//
// Çizim sabitleri (b0, d[16]):
//   0..3  model matrisi (sütun ana)        4..7  normal matrisi (modelin ters devriği)
//   8     taban renk (doğrusal rgba)       9     yayılım rengi (doğrusal rgb × şiddet), w = UV / üç düzlem ölçeği
//   10    metallik, pürüzlülük, örtme şiddeti, normal ölçeği
//   11    doku var mı: taban, metal-pürüzlülük, normal, örtme
//   14    x = yarı saydam (glTF BLEND): yayınık terim α ile çarpılır, aynasal çarpılmaz; çıktı alfası 1 − (1 − α)(1 − F(θ)),
//         F Schlick (glTF 2.0 Ek B: Fresnel karışımı; Real-Time Rendering 4. bs. §14.5.2 ince saydam yüzey). Tek arayüz: kırılma ve
//         camın iç yansımaları yoktur.
//   12    x = yayılım dokusu var mı, y = üç düzlemli izdüşüm, z = alfa kesme eşiği (0: kapalı), w = gölge alır
// Kare sabitleri (b1, f[64]): bkz. PbrRenderer.h.
// LOD öbeği varyantı (lodChunk = true; OBJECT_NORMALS 1, GEOMORPH 1; köşe düzeni LitVertexChunkLayout):
//  - Geomorph (Ulrich 2002 §5): köşe = konum + morph farkı (TEXCOORD2 / konum 4) × m, m = d[13].x. Farkın ucu ebeveyn
//    öbeğin aynı noktadaki yüzeyidir: m = 1 öbeği ebeveyn şeklinde, m = 0 kendi şeklinde gösterir. Gölge geçişi de aynısını yapar.
//    d[13].yz = öbeğin ebeveyn içindeki çeyreği (0/1), d[13].w = ebeveyn normal haritası var (t5).
//  - Nesne uzayı normal haritası: köşede ikinci doku koordinatı (TEXCOORD1 / konum 3) vardır; normal dokusu (t2) bu koordinatla, kenara sıkıştıran örnekleyiciyle (s3) okunur ve doğrusal [−1, 1]
// nesne uzayı normallerinin normalleştirilmemiş kutu süzgeçli ortalaması olarak yorumlanır (RGBA16F). Ortalamanın boyu
// |n̄| < 1 normal dağılımının genişliğidir: von Mises–Fisher yaklaşımıyla pürüzlülüğe eklenir (Han ve ark. 2007, "Frequency
// Domain Normal Map Filtering"; Neubelt & Pettineo 2013, "Crafting a Next-Gen Material Pipeline for The Order: 1886";
// Real-Time Rendering 4. bs. §9.13.1): κ = (3r − r³) / (1 − r²), α'² = α² + 2/κ (Toksvig 2005 düzeltmesinin GGX karşılığı).
// Geomorph sırasında öbeğin ve ebeveynin ortalama normalleri m ile doğrusal karışır (ikisi de ortalama: karışım da ortalamadır).
// Yüzey ayrıntısı (d[4].w = 1 / döşeme > 0; t14, "regolith" biçimi: RG eğim, B albedo sapması): yüzey gradyanı yöntemi (Blinn 1978,
// "Simulation of Wrinkled Surfaces"; Mikkelsen 2020, "Surface Gradient–Based Bump Mapping Framework", JCGT 9:3):
//  N' = normalize(N − (g − N (N·g))), g = Σ w_i g_i, üç düzlemli izdüşümün yükseklik gradyanları (GPU Gems 3 böl. 1).
//  Dört ölçek (1, 13, 169, 2197 döşeme): regolit kraterlerinin denge dağılımı ölçekten bağımsızdır; eğim uzunlukla azalır
//  (s ∝ L^(H−1), Hurst üssü H; Rosenburg ve ark. 2011, JGR 116, E02001). Son iki ölçek yükseklik haritasının (Ay'da ~1,9 km/piksel)
//  altındaki aralığı doldurur: uzak tepeler. Döşeme hücresi tam sayı blokla (d[7].xyz, 169 döşeme) adreslenir: float duyarlığı
//  bozulmadan desen 2197 blokta (3 m döşemede ~1100 km) bir yinelenir. Tekrar, döşemenin üçgen kafes
//  köşelerinde rastgele kaydırılıp ağırlıkla karıştırılmasıyla kırılır (Heitz & Neyret 2018, "High-Performance By-Example Noise
//  using a Histogram-Preserving Blending Operator"; Mikkelsen 2022, "Practical Real-Time Hex-Tiling"; eğimler doğrusal karışır).
//  Mip zinciri uzakta eğimi sıfıra ortalar; piksel döşemenin yarısını aşınca ölçek hiç örneklenmez. Geometriyi değiştirmez: siluet
//  ve düşen gölge oluşmaz.
// Örnekleme varyantı (instanced = true, INSTANCED 1): model matrisi yerine tampondaki konum, ölçek ve dördey (PbrRenderer.h).
// Dokular: t0 taban (sRGB), t1 metal-pürüzlülük (G = pürüzlülük, B = metallik), t2 normal, t3 örtme (R),
//          t4 yayılım (sRGB); t8 gölge haritası.
// Kademeli görüntü (yalnız LOD öbeği): t6 öbeğin renk dokusu (sRGB, normal haritasıyla aynı UV1), t7 ebeveyninki;
// d[15].x = var, .y = ebeveyn var. Geomorph sırasında normallerle aynı m ile karışır (PlanetRenderer.h).

#include "../RenderCore/Resources.h"
#include "AtmosphereShaders.h"
#include "CloudShaders.h"
#include "AerialShaders.h"

#include <string>

namespace Nebula::Pbr
{
    inline ShaderDescription CreatePbrShaderHLSL(bool lodChunk = false, bool instanced = false)
    {
        static const std::string common = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
cbuffer FrameData : register(b1) { float4 f[64]; };
struct VSInput
{
    float3 Position : POSITION; float3 Normal : NORMAL; float2 UV : TEXCOORD0;
#if OBJECT_NORMALS
    float2 UV1 : TEXCOORD1;
#endif
#if GEOMORPH
    float3 Morph : TEXCOORD2;
#endif
#if INSTANCED
    uint Instance : SV_InstanceID;
#endif
};
struct VSOutput
{
    float4 Position    : SV_POSITION;
    float3 World       : TEXCOORD0;
    float3 Local       : TEXCOORD1;
    float3 LocalNormal : TEXCOORD2;
    float2 UV          : TEXCOORD3;
    float2 UV1         : TEXCOORD4;
};
)hlsl";

        static const std::string vertex = common + R"hlsl(
#if INSTANCED
StructuredBuffer<float4> Instances : register(t0);   // örnek başına 3 (PbrRenderer.h, InstanceFloats)
float3 Rotate(float4 q, float3 v) { return v + 2.0f * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
#endif
VSOutput VSMain(VSInput input)
{
    // Sütun ana matrisler: float4x4(c0..c3) devrik yerleşir, mul(v, M) == M · v.
    float4x4 model = float4x4(d[0], d[1], d[2], d[3]);
    float4x4 viewProj = float4x4(f[0], f[1], f[2], f[3]);
    float3 position = input.Position;
#if GEOMORPH
    position += input.Morph * d[13].x;
#endif
    float4 world = mul(float4(position, 1.0f), model);
#if INSTANCED
    uint slot = ((uint)d[13].x + input.Instance) * 3u;
    float4 place = Instances[slot], turn = Instances[slot + 1u], extra = Instances[slot + 2u];
    position = Rotate(turn, position) * place.w;
    world = float4(place.xyz + position, 1.0f);
    position += float3(extra.y, extra.z, extra.y + extra.z);   // ayrıntı dokusu her kayada başka yerden (m)
#endif
    VSOutput o;
    o.Position = mul(world, viewProj);
    o.Position.z = o.Position.z * 0.5f + o.Position.w * 0.5f; // GL [-1,1] -> D3D [0,1]
    o.World = world.xyz;
    o.Local = position;
    o.LocalNormal = input.Normal;
#if INSTANCED
    o.LocalNormal = Rotate(turn, input.Normal);   // dünya ekseni: normal matrisi birimdir
#endif
    o.UV = input.UV * d[9].w;
#if OBJECT_NORMALS
    o.UV1 = input.UV1;
#elif INSTANCED
    o.UV1 = float2(extra.x, 0.0f);
#else
    o.UV1 = float2(0.0f, 0.0f);
#endif
    return o;
}
)hlsl";

        static const std::string pixel = common + R"hlsl(
Texture2D TexBase      : register(t0);
Texture2D TexMetalRough: register(t1);
Texture2D TexNormal    : register(t2);
Texture2D TexOcclusion : register(t3);
Texture2D TexEmissive  : register(t4);
Texture2D<float> ShadowMap : register(t8);
Texture2D ExposureTex : register(t10);
Texture2D EnvShTex : register(t12);
// Ortam ışığı (EnvironmentProbe.h): E(n) = Σ Â_l L_lm Y_lm(n) (Ramamoorthi & Hanrahan 2001).
float3 ShIrradiance(float3 n)
{
    float b[9] = { 0.282095f, 0.488603f * n.y, 0.488603f * n.z, 0.488603f * n.x, 1.092548f * n.x * n.y, 1.092548f * n.y * n.z,
                   0.315392f * (3.0f * n.z * n.z - 1.0f), 1.092548f * n.x * n.z, 0.546274f * (n.x * n.x - n.y * n.y) };
    float3 e = 3.1415927f * b[0] * EnvShTex.Load(int3(0, 0, 0)).rgb;
    [unroll] for (int k = 1; k < 4; ++k) e += 2.0943951f * b[k] * EnvShTex.Load(int3(k, 0, 0)).rgb;
    [unroll] for (int j = 4; j < 9; ++j) e += 0.7853982f * b[j] * EnvShTex.Load(int3(j, 0, 0)).rgb;
    return max(e, 0.0f);
}
Texture2D TexClouds : register(t11);
Texture2D CloudLayerTex : register(t15);
#define CLOUD_LOAD(x, y) CloudLayerTex.Load(int3(int(x), int(y), 0))
#define CK(i) f[50 + (i)]
Texture2D AerialTex : register(t16);
#define AERIAL_TEX(uv) AerialTex.SampleLevel(AtmoLutSampler, uv, 0)
#define AE(i) f[55 + (i)]
#define LOOP [loop]
//CLOUDREAD
//AERIALREAD
SamplerState MaterialSampler : register(s1);
SamplerComparisonState ShadowSampler : register(s2);
SamplerState MaterialClampSampler : register(s3);
Texture2D EnvSpecularTex : register(t13);
// Önceden süzülmüş aynasal ortam (EnvironmentProbe.h, Karis 2013): 128×64 eşdikdörtgen, 6 pürüzlülük katmanı, 1024 ölçekli.
float3 EnvSpecular(float3 r, float rough)
{
    float phi = atan2(r.z, r.x);
    if (phi < 0.0) phi += 6.2831853;
    float x = (phi / 6.2831853 * 128.0 + 1.0) / 130.0;
    float y = clamp(acos(clamp(r.y, -1.0, 1.0)) / 3.1415927 * 64.0, 0.5, 63.5);
    float l = clamp(rough, 0.0, 1.0) * 5.0, l0 = min(floor(l), 4.0);
    return lerp(EnvSpecularTex.SampleLevel(MaterialClampSampler, float2(x, (y + l0 * 64.0) / 384.0), 0).rgb, EnvSpecularTex.SampleLevel(MaterialClampSampler, float2(x, (y + (l0 + 1.0) * 64.0) / 384.0), 0).rgb, l - l0) / 1024.0;
}
Texture2D TexParentNormal : register(t5);
Texture2D TexDetail : register(t14);
Texture2D TexChunkColor : register(t6);
Texture2D TexParentColor : register(t7);

static const float PI = 3.14159265358979f;

float3 TriWeights(float3 n) { float3 b = pow(abs(n), 4.0f); return b / max(b.x + b.y + b.z, 1e-5f); }

float4 SampleMaterial(Texture2D tex, float2 uv, float3 lp, float3 w, bool tri)
{
    if (!tri) return tex.Sample(MaterialSampler, uv);
    float s = d[9].w;
    return tex.Sample(MaterialSampler, lp.zy * s) * w.x + tex.Sample(MaterialSampler, lp.xz * s) * w.y +
           tex.Sample(MaterialSampler, lp.xy * s) * w.z;
}

float3 CotangentFrameNormal(float3 N, float3 p, float2 uv, float3 tn)
{
    float3 dp1 = ddx(p), dp2 = ddy(p);
    float2 duv1 = ddx(uv), duv2 = ddy(uv);
    float3 dp2perp = cross(dp2, N), dp1perp = cross(N, dp1);
    float3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    float3 B = dp2perp * duv1.y + dp1perp * duv2.y;
    float invmax = rsqrt(max(max(dot(T, T), dot(B, B)), 1e-20f));
    return normalize(T * invmax * tn.x + B * invmax * tn.y + N * tn.z);
}

float D_GGX(float NoH, float a) { float a2 = a * a; float k = NoH * NoH * (a2 - 1.0f) + 1.0f; return a2 / (PI * k * k); }
float V_SmithGGXCorrelated(float NoV, float NoL, float a)
{
    float a2 = a * a;
    float gv = NoL * sqrt(NoV * NoV * (1.0f - a2) + a2);
    float gl = NoV * sqrt(NoL * NoL * (1.0f - a2) + a2);
    return 0.5f / max(gv + gl, 1e-6f);
}
float3 F_Schlick(float VoH, float3 F0) { return F0 + (1.0f - F0) * pow(1.0f - VoH, 5.0f); }

// Bulut örtüsü q noktasında (çizim uzayı): gövde çerçevesinde boylam/enlem → eşdikdörtgen UV (PlanetRenderer ile aynı).
// Türevler (dqx, dqy: q'nun ekran türevi) UV'ye analitik taşınır: uzakta doğru mip, yakında tam çözünürlük, boylam dikişinde
// kesiklik yok (Real-Time Rendering 4. bs. §6.2.2).
float CloudCoverage(float3 q, float3 dqx, float3 dqy)
{
    float3 n = normalize(q - f[40].xyz);
    float3 b = float3(dot(f[47].xyz, n), dot(f[48].xyz, n), dot(f[49].xyz, n));
    float2 uv = float2((atan2(b.y, b.x) + ATMO_PI) / (2.0f * ATMO_PI), (0.5f * ATMO_PI - asin(clamp(b.z, -1.0f, 1.0f))) / ATMO_PI);
    float ir = 1.0f / length(q - f[40].xyz), c2 = max(1.0f - b.z * b.z, 1e-6f);
    float3 bx = float3(dot(f[47].xyz, dqx), dot(f[48].xyz, dqx), dot(f[49].xyz, dqx)) * ir;
    float3 by = float3(dot(f[47].xyz, dqy), dot(f[48].xyz, dqy), dot(f[49].xyz, dqy)) * ir;
    float2 gx = float2((b.x * bx.y - b.y * bx.x) / (c2 * 2.0f * ATMO_PI), -bx.z / (sqrt(c2) * ATMO_PI));
    float2 gy = float2((b.x * by.y - b.y * by.x) / (c2 * 2.0f * ATMO_PI), -by.z / (sqrt(c2) * ATMO_PI));
    return TexClouds.SampleGrad(MaterialSampler, uv, gx, gy).r;
}

float3 Brdf(float3 N, float3 V, float3 L, float3 base, float metallic, float a, float3 F0)
{
    float3 H = normalize(V + L);
    float NoL = saturate(dot(N, L)), NoV = max(dot(N, V), 1e-4f), NoH = saturate(dot(N, H)), VoH = saturate(dot(V, H));
    float3 F = F_Schlick(VoH, F0);
    float3 spec = D_GGX(NoH, a) * V_SmithGGXCorrelated(NoV, NoL, a) * F;
    float3 diff = (1.0f - F) * (1.0f - metallic) * base / PI;
    return (diff + spec) * NoL;
}

// YAKLAŞIK YÖNTEM: Karis 2014, önceden integrali alınmış çevre BRDF'sinin analitik uydurması.
float3 EnvBrdfApprox(float3 F0, float roughness, float NoV)
{
    const float4 c0 = float4(-1.0f, -0.0275f, -0.572f, 0.022f);
    const float4 c1 = float4(1.0f, 0.0425f, 1.04f, -0.04f);
    float4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28f * NoV)) * r.x + r.y;
    float2 AB = float2(-1.04f, 1.04f) * a004 + r.zw;
    return F0 * AB.x + AB.y;
}

float ShadowFactor(float3 worldPos, float3 geomN, float3 L)
{
    if (f[9].w < 0.5f || d[12].w < 0.5f) return 1.0f;
    // Normal ofseti ışığa dik yüzeylerde büyür (gölge sivilcesi önlenir).
    float slope = 1.0f - saturate(dot(geomN, L));
    float3 p = worldPos + geomN * f[13].y * (0.25f + slope);
    float4x4 lightVP = float4x4(f[4], f[5], f[6], f[7]);
    float4 lp = mul(float4(p, 1.0f), lightVP);
    float3 ndc = lp.xyz / lp.w;
    float2 uv = float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f);
    float depth = ndc.z * 0.5f + 0.5f - f[13].z;
    if (depth >= 1.0f) return 1.0f;
    float texel = f[13].x, sum = 0.0f;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            sum += ShadowMap.SampleCmpLevelZero(ShadowSampler, uv + float2(x, y) * texel, depth);
    return sum / 9.0f;
}

#if DETAIL
uint DetailHash(int2 c, int period, uint salt)
{
    int2 m = ((c % period) + period) % period;
    uint h = (uint)m.x * 374761393u + (uint)m.y * 668265263u + salt * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
float3 DetailTile(float2 uv, int2 block, float2 gx, float2 gy, int period, uint salt)
{
    float2 cell = floor(uv), q = uv - cell;
    bool lower = q.x + q.y < 1.0f;
    float3 w = lower ? float3(1.0f - q.x - q.y, q.x, q.y) : float3(q.x + q.y - 1.0f, 1.0f - q.y, 1.0f - q.x);
    w = w * w * w; w *= w; w /= w.x + w.y + w.z;
    int2 corner[3] = { lower ? int2(0, 0) : int2(1, 1), int2(1, 0), int2(0, 1) };
    float3 sum = float3(0.0f, 0.0f, 0.0f);
    [loop] for (int k = 0; k < 3; ++k)
    {
        if (w[k] < 0.02f) continue;
        uint h = DetailHash(int2(cell) + block + corner[k], period, salt);
        float2 offset = float2(float(h & 1023u), float((h >> 10) & 1023u)) / 1024.0f;
        sum += w[k] * TexDetail.SampleGrad(MaterialSampler, q + offset, gx, gy).rgb;
    }
    return float3((sum.xy * 255.0f - 128.0f) / 127.0f, sum.z * 2.0f - 1.0f);
}
// p: nesne uzayı konumu (m), n: nesne uzayı normali. Dönüş: yükseklik gradyanı (xyz) ve albedo çarpanı (w).
float4 SurfaceDetail(float3 p, float3 n, float3 px, float3 py)
{
    float3 w = pow(abs(n), 8.0f);
    w /= w.x + w.y + w.z;
    float lx = length(px), ly = length(py), footprint = max(min(lx, ly), max(lx, ly) / 8.0f);
    float3 g = float3(0.0f, 0.0f, 0.0f);
    const float slopeOf[4] = { 1.0f, 0.5f, 0.35f, 0.25f }, albedoOf[4] = { 0.5f, 0.25f, 0.9f, 1.2f };
    const int periodOf[4] = { 169, 13, 2197, 169 };
    int3 block = (int3)(d[7].xyz + 0.5f);
    float albedo = 1.0f, rate = d[4].w;
    [loop] for (int layer = 0; layer < 4; ++layer)
    {
        if (footprint * rate < 0.5f)
        {
            float3 sx = float3(0.0f, 0.0f, 0.0f), sy = sx, sz = sx;
            int period = periodOf[layer];
            // Kaba ölçekler: blok = 169 döşeme. Üçüncü ölçekte döşemenin kendisi, dördüncüde 13'te biri (kalan kesire eklenir).
            int3 b = layer < 2 ? int3(0, 0, 0) : (layer == 2 ? block : block / 13);
            float3 q = p * rate + (layer == 3 ? (float3)(block - b * 13) / 13.0f : float3(0.0f, 0.0f, 0.0f));
            uint salt = (uint)(layer * 3);
            if (w.x > 0.02f) sx = DetailTile(q.zy, b.zy, px.zy * rate, py.zy * rate, period, salt) * w.x;
            if (w.y > 0.02f) sy = DetailTile(q.xz, b.xz, px.xz * rate, py.xz * rate, period, salt + 1u) * w.y;
            if (w.z > 0.02f) sz = DetailTile(q.xy, b.xy, px.xy * rate, py.xy * rate, period, salt + 2u) * w.z;
            g += slopeOf[layer] * (float3(0.0f, sx.y, sx.x) + float3(sy.x, 0.0f, sy.y) + float3(sz.x, sz.y, 0.0f));
            albedo *= 1.0f + albedoOf[layer] * (sx.z + sy.z + sz.z);
        }
        rate /= 13.0f;
    }
    return float4(g * d[6].w, max(albedo, 0.0f));
}
#endif

float4 PSMain(VSOutput input) : SV_TARGET
{
    bool tri = d[12].y > 0.5f;
    float4x4 normalMatrix = float4x4(d[4], d[5], d[6], d[7]);
    float3 ln = normalize(input.LocalNormal);
    float3 w = TriWeights(ln);

    float4 base = d[8];
    if (d[11].x > 0.5f) base *= SampleMaterial(TexBase, input.UV, input.Local, w, tri);
    float nightHi = -1.0f;   // gece ışıkları ayrıntısı (öbek dokusunun alfası √L; yoksa < 0)
#if OBJECT_NORMALS
    if (d[15].x > 0.5f)
    {
        // UV1 normal haritasının teksel merkezlerine göredir; renk dokusunun kenarı farklı olabilir: önce öbek kesri.
        float nw, nh, cw, chh;
        TexNormal.GetDimensions(nw, nh);
        TexChunkColor.GetDimensions(cw, chh);
        float2 fr = (input.UV1 * nw - 0.5f) / (nw - 1.0f);
        float4 cc = TexChunkColor.Sample(MaterialClampSampler, (0.5f + fr * (cw - 1.0f)) / cw);
#if GEOMORPH
        if (d[15].y > 0.5f)
        {
            float pw, ph;   // ebeveynin doku boyu farklı olabilir
            TexParentColor.GetDimensions(pw, ph);
            float2 up = (0.5f + (d[13].yz + fr) * 0.5f * (pw - 1.0f)) / pw;
            cc = lerp(cc, TexParentColor.Sample(MaterialClampSampler, up), d[13].x);
        }
#endif
        base = float4(d[8].rgb * cc.rgb, d[8].a);
        if (d[15].z > 0.5f) nightHi = cc.a * cc.a;
    }
#endif
#if INSTANCED
    base.rgb *= input.UV1.x;   // örneğin albedo çarpanı
#endif
    if (d[12].z > 0.0f) clip(base.a - d[12].z);
    if (d[14].x > 0.5f) base.rgb *= base.a;   // önçarpımlı yayınık
    float metallic = d[10].x, roughness = d[10].y;
    if (d[11].y > 0.5f) { float4 mr = SampleMaterial(TexMetalRough, input.UV, input.Local, w, tri); roughness *= mr.g; metallic *= mr.b; }
    roughness = clamp(roughness, 0.045f, 1.0f); // 0'da GGX tekilleşir (Karis 2013)
    float occlusion = 1.0f;
    if (d[11].w > 0.5f) occlusion = lerp(1.0f, SampleMaterial(TexOcclusion, input.UV, input.Local, w, tri).r, d[10].z);
    float3 emissive = d[9].rgb;
    float3 nightG = float3(1.0f, 1.0f, 1.0f);
    if (d[12].x > 0.5f) { nightG = SampleMaterial(TexEmissive, input.UV, input.Local, w, tri).rgb; emissive *= nightG; }
    if (nightHi >= 0.0f)
    {
        // Pan-sharpening (Brovey dönüşümü; Gillespie, Kahle & Walker 1987): ton kaba küresel dokudan (g / L_g), parlaklık
        // ince piramitten (L_hi). Kaba dokuda ışık yoksa sodyum lambası tonu (1, 0,78, 0,5).
        float lg = dot(nightG, float3(0.2126f, 0.7152f, 0.0722f));
        float3 hue = lg > 1e-3f ? nightG / lg : float3(1.0f, 0.78f, 0.5f) / 0.8066f;
        emissive = d[9].rgb * hue * nightHi;
    }

    float3 Ng = normalize(mul(float4(ln, 0.0f), normalMatrix).xyz);
    float3 detailG = float3(0.0f, 0.0f, 0.0f);
#if DETAIL
    float3 lp = input.Local * d[5].w, lpx = ddx(lp), lpy = ddy(lp);
    if (d[4].w > 0.0f)
    {
        float4 detail = SurfaceDetail(d[14].yzw + lp, ln, lpx, lpy);
        detailG = mul(float4(detail.xyz, 0.0f), normalMatrix).xyz * d[5].w;
        base.rgb *= detail.w;
    }
#endif
    float3 V = normalize(f[8].xyz - input.World);
    if (dot(Ng, V) < 0.0f) Ng = -Ng; // çift yüzlü çizimde arka yüz
    float3 N = Ng;
#if OBJECT_NORMALS
    if (d[11].z > 0.5f)
    {
        float3 avg = TexNormal.Sample(MaterialClampSampler, input.UV1).xyz;
#if GEOMORPH
        if (d[13].w > 0.5f)
        {
            // Ebeveyn haritasında aynı nokta: teksel merkezli UV → öbek kesri → ebeveyn kesri → ebeveyn UV'si.
            float w, h;
            TexNormal.GetDimensions(w, h);
            float2 fr = (input.UV1 * w - 0.5f) / (w - 1.0f);
            float2 up = (0.5f + (d[13].yz + fr) * 0.5f * (w - 1.0f)) / w;
            avg = lerp(avg, TexParentNormal.Sample(MaterialClampSampler, up).xyz, d[13].x);
        }
#endif
        float r = length(avg);
        if (r > 1e-4f)
        {
            N = normalize(mul(float4(avg / r, 0.0f), normalMatrix).xyz);
            r = min(r, 0.9999f);
            float kappa = (3.0f * r - r * r * r) / (1.0f - r * r);
            float a2 = roughness * roughness * roughness * roughness + 2.0f / kappa;
            roughness = min(sqrt(sqrt(a2)), 1.0f);
        }
    }
#else
    if (d[11].z > 0.5f)
    {
        float s = d[10].w;
        if (!tri)
        {
            float3 tn = TexNormal.Sample(MaterialSampler, input.UV).xyz * 2.0f - 1.0f;
            tn.xy *= s;
            N = CotangentFrameNormal(Ng, input.World, input.UV, normalize(tn));
        }
        else
        {
            float sc = d[9].w;
            float3 tx = TexNormal.Sample(MaterialSampler, input.Local.zy * sc).xyz * 2.0f - 1.0f;
            float3 ty = TexNormal.Sample(MaterialSampler, input.Local.xz * sc).xyz * 2.0f - 1.0f;
            float3 tz = TexNormal.Sample(MaterialSampler, input.Local.xy * sc).xyz * 2.0f - 1.0f;
            tx.xy *= s; ty.xy *= s; tz.xy *= s;
            tx = float3(tx.xy + ln.zy, abs(tx.z) * ln.x);
            ty = float3(ty.xy + ln.xz, abs(ty.z) * ln.y);
            tz = float3(tz.xy + ln.xy, abs(tz.z) * ln.z);
            float3 localN = normalize(tx.zyx * w.x + ty.xzy * w.y + tz.xyz * w.z);
            N = normalize(mul(float4(localN, 0.0f), normalMatrix).xyz);
            if (dot(N, Ng) < 0.0f) N = -N;
        }
    }
#endif

#if DETAIL
    if (d[4].w > 0.0f)
    {
        // Gradyan nesne uzayında, birim uzunluk başına (boyutsuz eğim): normal matrisinin ölçeği d[5].w ile geri alınır.
        N = normalize(N - (detailG - N * dot(N, detailG)));
    }
#endif

    float a = roughness * roughness;
    float3 F0 = lerp(float3(0.04f, 0.04f, 0.04f), base.rgb, metallic);
    float3 color = 0.0f;

    // Yönlü ışık (güneş) + gölge; atmosfer varsa güneş ışığı yüzeye inerken süzülür
    float3 L = normalize(f[9].xyz);
    Atmo atmo = AtmoLoad(f[40], f[41], f[42], f[43], f[44], L, f[10].rgb);
    float3 sunLight = f[10].rgb;
    if (atmo.on > 0.5f) sunLight *= AtmoSunTransmittance(atmo, input.World);
    // Bulut katmanı (f[46..49], t11). YAKLAŞIK YÖNTEM: hacimsel bulut yerine yüzeyden sabit yükseklikte ince küresel
    // kabuk; örtü haritasının değeri kabuğun donukluğu α (görüş ve güneş ışını için geçirgenlik 1 − α), bulut Lambert
    // yansıtıcı (albedo f[46].z). Kabuk yarıçapı noktanın elipsoit yarıçapı + yükseklik (yerel küre). Kamera kabuğun
    // dışındaysa görüş ışınının kabuğa giriş noktası örtülür; yerdeki nokta güneşe giden ışının kabuktan çıkış noktasının
    // gölgesinde kalır (ışın–küre: Haines ve ark. 2019, Ray Tracing Gems böl. 7).
    float cloudAlpha = 0.0f;
    float3 dWx = ddx(input.World), dWy = ddy(input.World);
    float3 cloudColor = float3(0.0f, 0.0f, 0.0f);
    if (atmo.on > 0.5f && f[46].y > 0.5f)
    {
        float3 pc = input.World - atmo.c;
        float rp = length(pc);
        float Rc = AtmoSurfaceRadius(atmo, pc / max(rp, 1.0f)) + f[46].x;
        if (rp < Rc)
        {
            float t0, t1, lit = 1.0f;
            if (AtmoRaySphere(pc, L, Rc, t0, t1) && t1 > 0.0f) lit = 1.0f - CloudCoverage(input.World + L * t1, dWx, dWy);
            if (f[50].w > 0.5f) lit = CloudShadowAt(atmo, input.World, lit);   // bulut gölge haritası (CloudShaders.h)
            sunLight *= lit;
            float3 oc = f[8].xyz - atmo.c;
            float3 toP = input.World - f[8].xyz;
            float dist = length(toP);
            float3 dv = toP / max(dist, 1e-6f);
            if (f[50].w < 0.5f && length(oc) > Rc && AtmoRaySphere(oc, dv, Rc, t0, t1) && t0 > 0.0f && t0 < dist)
            {
                float3 q = f[8].xyz + dv * t0;
                cloudAlpha = CloudCoverage(q, dWx * (t0 / dist), dWy * (t0 / dist));
                float3 nq = normalize(q - atmo.c);
                cloudColor = f[46].z / ATMO_PI * max(dot(nq, L), 0.0f) * f[10].rgb * AtmoSunTransmittance(atmo, q);
            }
        }
    }
    color += Brdf(N, V, L, base.rgb, metallic, a, F0) * sunLight * (f[32].w > 1.5f ? 1.0f : ShadowFactor(input.World, Ng, L));

    // Ay ışığı (f[32] yön + bayrak, f[33] ışınım): ikinci yönlü ışık; atmosferde Güneş ışığı gibi süzülür, gezegen
    // gölgesi dahil (aynı geçirgenlik, Ay yönüyle). Gölge haritası yalnız Güneş tutulmadayken Ay'ındır (bayrak 2).
    if (f[32].w > 0.5f)
    {
        float3 M = normalize(f[32].xyz);
        float3 moonLight = f[33].rgb;
        if (atmo.on > 0.5f) { Atmo am = atmo; am.sunDir = M; moonLight *= AtmoSunTransmittance(am, input.World); }
        color += Brdf(N, V, M, base.rgb, metallic, a, F0) * moonLight * (f[32].w > 1.5f ? ShadowFactor(input.World, Ng, M) : 1.0f);
    }

    // Nokta ışıklar
    int count = (int)(f[10].w + 0.5f);
    for (int i = 0; i < 8; ++i)
    {
        if (i >= count) break;
        float4 pl = f[16 + i * 2];
        float3 toLight = pl.xyz - input.World;
        float dist2 = max(dot(toLight, toLight), 1e-4f);
        float ratio = dist2 / max(pl.w * pl.w, 1e-6f);
        float window = saturate(1.0f - ratio * ratio);
        float atten = window * window / dist2;
        color += Brdf(N, V, toLight * rsqrt(dist2), base.rgb, metallic, a, F0) * f[17 + i * 2].rgb * atten;
    }

    // YAKLAŞIK YÖNTEM: yarıküre ortam ışığı (gök / zemin)
    float NoV = max(dot(N, V), 1e-4f);
    float3 R = reflect(-V, N);
    float3 hemiN = lerp(f[12].rgb, f[11].rgb, N.y * 0.5f + 0.5f);
    float3 hemiR = lerp(f[12].rgb, f[11].rgb, R.y * 0.5f + 0.5f);
    if (f[45].y > 0.5f)
    {
        // Ortam yoklaması: yayınık ışıklılık = (taban/π)·E(n); aynasal = GGX ile süzülmüş ortam (split sum, Karis 2013).
        hemiN = ShIrradiance(N) * (1.0f / 3.1415927f);
        hemiR = EnvSpecular(R, roughness);
    }
    float3 ambient = hemiN * base.rgb * (1.0f - metallic) + hemiR * EnvBrdfApprox(F0, roughness, NoV);
    color += ambient * occlusion + emissive;
    color = lerp(color, cloudColor, cloudAlpha);   // bulut yüzeyin (ve gece ışıklarının) önünde

    // Üstel sis
    if (f[14].w > 0.0f)
    {
        float vis = exp(-f[14].w * length(f[8].xyz - input.World));
        color = lerp(f[14].rgb, color, vis);
    }
    // Havadan perspektif: kameradan bu noktaya atmosfer
    if (atmo.on > 0.5f)
    {
        float3 toP = input.World - f[8].xyz;
        float dist = length(toP);
        float3 atmoT;
        float3 atmoIn;
        [branch] if (f[56].w > 0.5f) atmoIn = AerialRead(atmo, toP / max(dist, 1e-6f), dist, atmoT);   // tablo (AerialShaders.h)
        else atmoIn = AtmoScatter(atmo, f[8].xyz, toP / max(dist, 1e-6f), dist, atmoT);
        color = color * atmoT + atmoIn * (d[14].x > 0.5f ? base.a : 1.0f);
        if (f[50].w > 0.5f)
        {
            float4 cloud = CloudInFront(input.Position.xy, dist);
            color = color * cloud.a + cloud.rgb * (d[14].x > 0.5f ? base.a : 1.0f);
        }
    }
    if (f[45].x > 0.5f) color *= exp2(ExposureTex.Load(int3(0, 0, 0)).r);
    color = min(color, 6.0e4f);   // RGBA16F hedefin üst sınırı (65 504): taşma sonsuz/NaN üretmesin (Güneş diski)
    float alpha = base.a;
    if (d[14].x > 0.5f) alpha = 1.0f - (1.0f - base.a) * (1.0f - F_Schlick(NoV, F0).g);
    return float4(color, alpha);
}
)hlsl";

        const std::string define = std::string(lodChunk ? "#define OBJECT_NORMALS 1\n#define GEOMORPH 1\n" : "#define OBJECT_NORMALS 0\n#define GEOMORPH 0\n")
            + (instanced ? "#define INSTANCED 1\n" : "#define INSTANCED 0\n") + "#define DETAIL 1\n";
        return { ShaderLanguage::HLSL, define + vertex, define + AtmosphereHlslLut() + AtmosphereLibrarySource() + WithAerialRead(WithCloudRead(pixel)),
            instanced ? "PBR Surface Shader, instanced (HLSL)" : lodChunk ? "PBR Surface Shader, LOD chunk (HLSL)" : "PBR Surface Shader (HLSL)" };
    }

    inline ShaderDescription CreatePbrShaderGLSL(bool lodChunk = false, bool instanced = false)
    {
        static const char* vertex = R"glsl(#version 330 core
layout(location = 0) in vec3 a_Position;
layout(location = 1) in vec3 a_Normal;
layout(location = 2) in vec2 a_UV;
#if OBJECT_NORMALS
layout(location = 3) in vec2 a_UV1;
#endif
#if GEOMORPH
layout(location = 4) in vec3 a_Morph;
#endif
uniform vec4 u_Data[16];
#if INSTANCED
layout(std430, binding = 0) readonly buffer InstanceData { vec4 Instances[]; };
vec3 Rotate(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
#endif
uniform vec4 u_Frame[64];
out vec3 v_World;
out vec3 v_Local;
out vec3 v_LocalNormal;
out vec2 v_UV;
out vec2 v_UV1;
void main()
{
    mat4 model = mat4(u_Data[0], u_Data[1], u_Data[2], u_Data[3]);
    mat4 viewProj = mat4(u_Frame[0], u_Frame[1], u_Frame[2], u_Frame[3]);
    vec3 position = a_Position;
#if GEOMORPH
    position += a_Morph * u_Data[13].x;
#endif
    vec4 world = model * vec4(position, 1.0);
#if INSTANCED
    int slot = (int(u_Data[13].x) + gl_InstanceID) * 3;
    vec4 place = Instances[slot], turn = Instances[slot + 1], extra = Instances[slot + 2];
    position = Rotate(turn, position) * place.w;
    world = vec4(place.xyz + position, 1.0);
    position += vec3(extra.y, extra.z, extra.y + extra.z);
#endif
    v_World = world.xyz;
    v_Local = position;
    v_LocalNormal = a_Normal;
#if INSTANCED
    v_LocalNormal = Rotate(turn, a_Normal);
#endif
    v_UV = a_UV * u_Data[9].w;
#if OBJECT_NORMALS
    v_UV1 = a_UV1;
#elif INSTANCED
    v_UV1 = vec2(extra.x, 0.0);
#else
    v_UV1 = vec2(0.0);
#endif
    gl_Position = viewProj * world;
}
)glsl";

        static const char* fragment = R"glsl(#version 330 core
in vec3 v_World;
in vec3 v_Local;
in vec3 v_LocalNormal;
in vec2 v_UV;
in vec2 v_UV1;
uniform vec4 u_Data[16];
uniform vec4 u_Frame[64];
uniform sampler2D u_Tex0; // taban renk
uniform sampler2D u_Tex1; // metal-pürüzlülük
uniform sampler2D u_Tex2; // normal
uniform sampler2D u_Tex3; // örtme
uniform sampler2D u_Tex4; // yayılım
uniform sampler2D u_Tex5; // ebeveyn öbeğin normal haritası (geomorph)
uniform sampler2D u_Tex6; // öbeğin kademeli görüntü rengi
uniform sampler2D u_Tex7; // ebeveyn öbeğinki (geomorph)
uniform sampler2D u_Detail; // yüzey ayrıntısı
uniform sampler2DShadow u_ShadowMap;
uniform sampler2D u_Exposure;
uniform sampler2D u_Clouds;
uniform sampler2D u_CloudLayer;
#define CLOUD_LOAD(x, y) texelFetch(u_CloudLayer, ivec2(int(x), int(y)), 0)
#define CK(i) u_Frame[50 + (i)]
uniform sampler2D u_Aerial;
#define AERIAL_TEX(uv) textureLod(u_Aerial, uv, 0.0)
#define AE(i) u_Frame[55 + (i)]
//CLOUDREAD
//AERIALREAD
uniform sampler2D u_EnvSH;
uniform sampler2D u_EnvSpecular;
// Önceden süzülmüş aynasal ortam (EnvironmentProbe.h, Karis 2013): 128×64 eşdikdörtgen, 6 pürüzlülük katmanı, 1024 ölçekli.
vec3 EnvSpecular(vec3 r, float rough)
{
    float phi = atan(r.z, r.x);
    if (phi < 0.0) phi += 6.2831853;
    float x = (phi / 6.2831853 * 128.0 + 1.0) / 130.0;
    float y = clamp(acos(clamp(r.y, -1.0, 1.0)) / 3.1415927 * 64.0, 0.5, 63.5);
    float l = clamp(rough, 0.0, 1.0) * 5.0, l0 = min(floor(l), 4.0);
    return mix(textureLod(u_EnvSpecular, vec2(x, (y + l0 * 64.0) / 384.0), 0.0).rgb, textureLod(u_EnvSpecular, vec2(x, (y + (l0 + 1.0) * 64.0) / 384.0), 0.0).rgb, l - l0) / 1024.0;
}
vec3 ShIrradiance(vec3 n)
{
    float b[9] = float[9](0.282095, 0.488603 * n.y, 0.488603 * n.z, 0.488603 * n.x, 1.092548 * n.x * n.y, 1.092548 * n.y * n.z,
                          0.315392 * (3.0 * n.z * n.z - 1.0), 1.092548 * n.x * n.z, 0.546274 * (n.x * n.x - n.y * n.y));
    vec3 e = 3.1415927 * b[0] * texelFetch(u_EnvSH, ivec2(0, 0), 0).rgb;
    for (int k = 1; k < 4; ++k) e += 2.0943951 * b[k] * texelFetch(u_EnvSH, ivec2(k, 0), 0).rgb;
    for (int j = 4; j < 9; ++j) e += 0.7853982 * b[j] * texelFetch(u_EnvSH, ivec2(j, 0), 0).rgb;
    return max(e, vec3(0.0));
}
out vec4 FragColor;

const float PI = 3.14159265358979;

vec3 TriWeights(vec3 n) { vec3 b = pow(abs(n), vec3(4.0)); return b / max(b.x + b.y + b.z, 1e-5); }

vec4 SampleMaterial(sampler2D tex, vec2 uv, vec3 lp, vec3 w, bool tri)
{
    if (!tri) return texture(tex, uv);
    float s = u_Data[9].w;
    return texture(tex, lp.zy * s) * w.x + texture(tex, lp.xz * s) * w.y + texture(tex, lp.xy * s) * w.z;
}

vec3 CotangentFrameNormal(vec3 N, vec3 p, vec2 uv, vec3 tn)
{
    vec3 dp1 = dFdx(p), dp2 = dFdy(p);
    vec2 duv1 = dFdx(uv), duv2 = dFdy(uv);
    vec3 dp2perp = cross(dp2, N), dp1perp = cross(N, dp1);
    vec3 T = dp2perp * duv1.x + dp1perp * duv2.x;
    vec3 B = dp2perp * duv1.y + dp1perp * duv2.y;
    float invmax = inversesqrt(max(max(dot(T, T), dot(B, B)), 1e-20));
    return normalize(T * invmax * tn.x + B * invmax * tn.y + N * tn.z);
}

float D_GGX(float NoH, float a) { float a2 = a * a; float k = NoH * NoH * (a2 - 1.0) + 1.0; return a2 / (PI * k * k); }
float V_SmithGGXCorrelated(float NoV, float NoL, float a)
{
    float a2 = a * a;
    float gv = NoL * sqrt(NoV * NoV * (1.0 - a2) + a2);
    float gl = NoV * sqrt(NoL * NoL * (1.0 - a2) + a2);
    return 0.5 / max(gv + gl, 1e-6);
}
vec3 F_Schlick(float VoH, vec3 F0) { return F0 + (1.0 - F0) * pow(1.0 - VoH, 5.0); }

// Bulut örtüsü q noktasında (HLSL CloudCoverage ile aynı).
float CloudCoverage(vec3 q, vec3 dqx, vec3 dqy)
{
    vec3 n = normalize(q - u_Frame[40].xyz);
    vec3 b = vec3(dot(u_Frame[47].xyz, n), dot(u_Frame[48].xyz, n), dot(u_Frame[49].xyz, n));
    vec2 uv = vec2((atan(b.y, b.x) + ATMO_PI) / (2.0 * ATMO_PI), (0.5 * ATMO_PI - asin(clamp(b.z, -1.0, 1.0))) / ATMO_PI);
    float ir = 1.0 / length(q - u_Frame[40].xyz), c2 = max(1.0 - b.z * b.z, 1e-6);
    vec3 bx = vec3(dot(u_Frame[47].xyz, dqx), dot(u_Frame[48].xyz, dqx), dot(u_Frame[49].xyz, dqx)) * ir;
    vec3 by = vec3(dot(u_Frame[47].xyz, dqy), dot(u_Frame[48].xyz, dqy), dot(u_Frame[49].xyz, dqy)) * ir;
    vec2 gx = vec2((b.x * bx.y - b.y * bx.x) / (c2 * 2.0 * ATMO_PI), -bx.z / (sqrt(c2) * ATMO_PI));
    vec2 gy = vec2((b.x * by.y - b.y * by.x) / (c2 * 2.0 * ATMO_PI), -by.z / (sqrt(c2) * ATMO_PI));
    return textureGrad(u_Clouds, uv, gx, gy).r;
}

vec3 Brdf(vec3 N, vec3 V, vec3 L, vec3 base, float metallic, float a, vec3 F0)
{
    vec3 H = normalize(V + L);
    float NoL = clamp(dot(N, L), 0.0, 1.0), NoV = max(dot(N, V), 1e-4), NoH = clamp(dot(N, H), 0.0, 1.0), VoH = clamp(dot(V, H), 0.0, 1.0);
    vec3 F = F_Schlick(VoH, F0);
    vec3 spec = D_GGX(NoH, a) * V_SmithGGXCorrelated(NoV, NoL, a) * F;
    vec3 diff = (1.0 - F) * (1.0 - metallic) * base / PI;
    return (diff + spec) * NoL;
}

// YAKLAŞIK YÖNTEM: Karis 2014, önceden integrali alınmış çevre BRDF'sinin analitik uydurması.
vec3 EnvBrdfApprox(vec3 F0, float roughness, float NoV)
{
    const vec4 c0 = vec4(-1.0, -0.0275, -0.572, 0.022);
    const vec4 c1 = vec4(1.0, 0.0425, 1.04, -0.04);
    vec4 r = roughness * c0 + c1;
    float a004 = min(r.x * r.x, exp2(-9.28 * NoV)) * r.x + r.y;
    vec2 AB = vec2(-1.04, 1.04) * a004 + r.zw;
    return F0 * AB.x + AB.y;
}

float ShadowFactor(vec3 worldPos, vec3 geomN, vec3 L)
{
    if (u_Frame[9].w < 0.5 || u_Data[12].w < 0.5) return 1.0;
    float slope = 1.0 - clamp(dot(geomN, L), 0.0, 1.0);
    vec3 p = worldPos + geomN * u_Frame[13].y * (0.25 + slope);
    mat4 lightVP = mat4(u_Frame[4], u_Frame[5], u_Frame[6], u_Frame[7]);
    vec4 lp = lightVP * vec4(p, 1.0);
    vec3 ndc = lp.xyz / lp.w;
    vec2 uv = ndc.xy * 0.5 + 0.5;
    float depth = ndc.z * 0.5 + 0.5 - u_Frame[13].z;
    if (depth >= 1.0) return 1.0;
    float texel = u_Frame[13].x, sum = 0.0;
    for (int y = -1; y <= 1; ++y)
        for (int x = -1; x <= 1; ++x)
            sum += textureLod(u_ShadowMap, vec3(uv + vec2(x, y) * texel, depth), 0.0);
    return sum / 9.0;
}

#if DETAIL
uint DetailHash(ivec2 c, int period, uint salt)
{
    ivec2 m = ((c % ivec2(period)) + ivec2(period)) % ivec2(period);
    uint h = uint(m.x) * 374761393u + uint(m.y) * 668265263u + salt * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
vec3 DetailTile(vec2 uv, ivec2 block, vec2 gx, vec2 gy, int period, uint salt)
{
    vec2 cell = floor(uv), q = uv - cell;
    bool lower = q.x + q.y < 1.0;
    vec3 w = lower ? vec3(1.0 - q.x - q.y, q.x, q.y) : vec3(q.x + q.y - 1.0, 1.0 - q.y, 1.0 - q.x);
    w = w * w * w; w *= w; w /= w.x + w.y + w.z;
    ivec2 corner[3] = ivec2[3](lower ? ivec2(0, 0) : ivec2(1, 1), ivec2(1, 0), ivec2(0, 1));
    vec3 sum = vec3(0.0, 0.0, 0.0);
    for (int k = 0; k < 3; ++k)
    {
        if (w[k] < 0.02) continue;
        uint h = DetailHash(ivec2(cell) + block + corner[k], period, salt);
        vec2 offset = vec2(float(h & 1023u), float((h >> 10) & 1023u)) / 1024.0;
        sum += w[k] * textureGrad(u_Detail, q + offset, gx, gy).rgb;
    }
    return vec3((sum.xy * 255.0 - 128.0) / 127.0, sum.z * 2.0 - 1.0);
}
// p: nesne uzayı konumu (m), n: nesne uzayı normali. Dönüş: yükseklik gradyanı (xyz) ve albedo çarpanı (w).
vec4 SurfaceDetail(vec3 p, vec3 n, vec3 px, vec3 py)
{
    vec3 w = pow(abs(n), vec3(8.0));
    w /= w.x + w.y + w.z;
    float lx = length(px), ly = length(py), footprint = max(min(lx, ly), max(lx, ly) / 8.0);
    vec3 g = vec3(0.0, 0.0, 0.0);
    const float slopeOf[4] = float[4](1.0, 0.5, 0.35, 0.25), albedoOf[4] = float[4](0.5, 0.25, 0.9, 1.2);
    const int periodOf[4] = int[4](169, 13, 2197, 169);
    ivec3 block = ivec3(u_Data[7].xyz + 0.5);
    float albedo = 1.0, rate = u_Data[4].w;
    for (int layer = 0; layer < 4; ++layer)
    {
        if (footprint * rate < 0.5)
        {
            vec3 sx = vec3(0.0, 0.0, 0.0), sy = sx, sz = sx;
            int period = periodOf[layer];
            ivec3 b = layer < 2 ? ivec3(0) : (layer == 2 ? block : block / 13);
            vec3 q = p * rate + (layer == 3 ? vec3(block - b * 13) / 13.0 : vec3(0.0));
            uint salt = uint(layer * 3);
            if (w.x > 0.02) sx = DetailTile(q.zy, b.zy, px.zy * rate, py.zy * rate, period, salt) * w.x;
            if (w.y > 0.02) sy = DetailTile(q.xz, b.xz, px.xz * rate, py.xz * rate, period, salt + 1u) * w.y;
            if (w.z > 0.02) sz = DetailTile(q.xy, b.xy, px.xy * rate, py.xy * rate, period, salt + 2u) * w.z;
            g += slopeOf[layer] * (vec3(0.0, sx.y, sx.x) + vec3(sy.x, 0.0, sy.y) + vec3(sz.x, sz.y, 0.0));
            albedo *= 1.0 + albedoOf[layer] * (sx.z + sy.z + sz.z);
        }
        rate /= 13.0;
    }
    return vec4(g * u_Data[6].w, max(albedo, 0.0));
}
#endif

void main()
{
    bool tri = u_Data[12].y > 0.5;
    mat4 normalMatrix = mat4(u_Data[4], u_Data[5], u_Data[6], u_Data[7]);
    vec3 ln = normalize(v_LocalNormal);
    vec3 w = TriWeights(ln);

    vec4 base = u_Data[8];
    if (u_Data[11].x > 0.5) base *= SampleMaterial(u_Tex0, v_UV, v_Local, w, tri);
    float nightHi = -1.0;
#if OBJECT_NORMALS
    if (u_Data[15].x > 0.5)
    {
        float nw = float(textureSize(u_Tex2, 0).x), cw = float(textureSize(u_Tex6, 0).x);
        vec2 fr = (v_UV1 * nw - 0.5) / (nw - 1.0);
        vec4 cc = texture(u_Tex6, (0.5 + fr * (cw - 1.0)) / cw);
#if GEOMORPH
        if (u_Data[15].y > 0.5)
        {
            float pw = float(textureSize(u_Tex7, 0).x);   // ebeveynin doku boyu farklı olabilir
            vec2 up = (0.5 + (u_Data[13].yz + fr) * 0.5 * (pw - 1.0)) / pw;
            cc = mix(cc, texture(u_Tex7, up), u_Data[13].x);
        }
#endif
        base = vec4(u_Data[8].rgb * cc.rgb, u_Data[8].a);
        if (u_Data[15].z > 0.5) nightHi = cc.a * cc.a;
    }
#endif
#if INSTANCED
    base.rgb *= v_UV1.x;
#endif
    if (u_Data[12].z > 0.0 && base.a < u_Data[12].z) discard;
    float metallic = u_Data[10].x, roughness = u_Data[10].y;
    if (u_Data[11].y > 0.5) { vec4 mr = SampleMaterial(u_Tex1, v_UV, v_Local, w, tri); roughness *= mr.g; metallic *= mr.b; }
    roughness = clamp(roughness, 0.045, 1.0);
    float occlusion = 1.0;
    if (u_Data[11].w > 0.5) occlusion = mix(1.0, SampleMaterial(u_Tex3, v_UV, v_Local, w, tri).r, u_Data[10].z);
    vec3 emissive = u_Data[9].rgb;
    vec3 nightG = vec3(1.0);
    if (u_Data[12].x > 0.5) { nightG = SampleMaterial(u_Tex4, v_UV, v_Local, w, tri).rgb; emissive *= nightG; }
    if (nightHi >= 0.0)
    {
        // Pan-sharpening (Brovey dönüşümü; HLSL ile aynı).
        float lg = dot(nightG, vec3(0.2126, 0.7152, 0.0722));
        vec3 hue = lg > 1e-3 ? nightG / lg : vec3(1.0, 0.78, 0.5) / 0.8066;
        emissive = u_Data[9].rgb * hue * nightHi;
    }

    vec3 Ng = normalize((normalMatrix * vec4(ln, 0.0)).xyz);
    vec3 detailG = vec3(0.0);
#if DETAIL
    vec3 lp = v_Local * u_Data[5].w, lpx = dFdx(lp), lpy = dFdy(lp);
    if (u_Data[4].w > 0.0)
    {
        vec4 detail = SurfaceDetail(u_Data[14].yzw + lp, ln, lpx, lpy);
        detailG = (normalMatrix * vec4(detail.xyz, 0.0)).xyz * u_Data[5].w;
        base.rgb *= detail.w;
    }
#endif
    vec3 V = normalize(u_Frame[8].xyz - v_World);
    if (dot(Ng, V) < 0.0) Ng = -Ng;
    vec3 N = Ng;
#if OBJECT_NORMALS
    if (u_Data[11].z > 0.5)
    {
        vec3 avg = texture(u_Tex2, v_UV1).xyz;
#if GEOMORPH
        if (u_Data[13].w > 0.5)
        {
            float w = float(textureSize(u_Tex2, 0).x);
            vec2 fr = (v_UV1 * w - 0.5) / (w - 1.0);
            vec2 up = (0.5 + (u_Data[13].yz + fr) * 0.5 * (w - 1.0)) / w;
            avg = mix(avg, texture(u_Tex5, up).xyz, u_Data[13].x);
        }
#endif
        float r = length(avg);
        if (r > 1e-4)
        {
            N = normalize((normalMatrix * vec4(avg / r, 0.0)).xyz);
            r = min(r, 0.9999);
            float kappa = (3.0 * r - r * r * r) / (1.0 - r * r);
            float a2 = roughness * roughness * roughness * roughness + 2.0 / kappa;
            roughness = min(sqrt(sqrt(a2)), 1.0);
        }
    }
#else
    if (u_Data[11].z > 0.5)
    {
        float s = u_Data[10].w;
        if (!tri)
        {
            vec3 tn = texture(u_Tex2, v_UV).xyz * 2.0 - 1.0;
            tn.xy *= s;
            N = CotangentFrameNormal(Ng, v_World, v_UV, normalize(tn));
        }
        else
        {
            float sc = u_Data[9].w;
            vec3 tx = texture(u_Tex2, v_Local.zy * sc).xyz * 2.0 - 1.0;
            vec3 ty = texture(u_Tex2, v_Local.xz * sc).xyz * 2.0 - 1.0;
            vec3 tz = texture(u_Tex2, v_Local.xy * sc).xyz * 2.0 - 1.0;
            tx.xy *= s; ty.xy *= s; tz.xy *= s;
            tx = vec3(tx.xy + ln.zy, abs(tx.z) * ln.x);
            ty = vec3(ty.xy + ln.xz, abs(ty.z) * ln.y);
            tz = vec3(tz.xy + ln.xy, abs(tz.z) * ln.z);
            vec3 localN = normalize(tx.zyx * w.x + ty.xzy * w.y + tz.xyz * w.z);
            N = normalize((normalMatrix * vec4(localN, 0.0)).xyz);
            if (dot(N, Ng) < 0.0) N = -N;
        }
    }
#endif

#if DETAIL
    if (u_Data[4].w > 0.0)
    {
        // Gradyan nesne uzayında, birim uzunluk başına (boyutsuz eğim): normal matrisinin ölçeği d[5].w ile geri alınır.
        N = normalize(N - (detailG - N * dot(N, detailG)));
    }
#endif

    float a = roughness * roughness;
    vec3 F0 = mix(vec3(0.04), base.rgb, metallic);
    vec3 color = vec3(0.0);

    vec3 L = normalize(u_Frame[9].xyz);
    Atmo atmo = AtmoLoad(u_Frame[40], u_Frame[41], u_Frame[42], u_Frame[43], u_Frame[44], L, u_Frame[10].rgb);
    vec3 sunLight = u_Frame[10].rgb;
    if (atmo.on > 0.5) sunLight *= AtmoSunTransmittance(atmo, v_World);
    // Bulut katmanı: HLSL gövdesindeki açıklama (yaklaşık yöntem: ince küresel kabuk).
    float cloudAlpha = 0.0;
    vec3 dWx = dFdx(v_World), dWy = dFdy(v_World);
    vec3 cloudColor = vec3(0.0);
    if (atmo.on > 0.5 && u_Frame[46].y > 0.5)
    {
        vec3 pc = v_World - atmo.c;
        float rp = length(pc);
        float Rc = AtmoSurfaceRadius(atmo, pc / max(rp, 1.0)) + u_Frame[46].x;
        if (rp < Rc)
        {
            float t0, t1, lit = 1.0;
            if (AtmoRaySphere(pc, L, Rc, t0, t1) && t1 > 0.0) lit = 1.0 - CloudCoverage(v_World + L * t1, dWx, dWy);
            if (u_Frame[50].w > 0.5) lit = CloudShadowAt(atmo, v_World, lit);
            sunLight *= lit;
            vec3 oc = u_Frame[8].xyz - atmo.c;
            vec3 toP = v_World - u_Frame[8].xyz;
            float dist = length(toP);
            vec3 dv = toP / max(dist, 1e-6);
            if (u_Frame[50].w < 0.5 && length(oc) > Rc && AtmoRaySphere(oc, dv, Rc, t0, t1) && t0 > 0.0 && t0 < dist)
            {
                vec3 q = u_Frame[8].xyz + dv * t0;
                cloudAlpha = CloudCoverage(q, dWx * (t0 / dist), dWy * (t0 / dist));
                vec3 nq = normalize(q - atmo.c);
                cloudColor = u_Frame[46].z / ATMO_PI * max(dot(nq, L), 0.0) * u_Frame[10].rgb * AtmoSunTransmittance(atmo, q);
            }
        }
    }
    color += Brdf(N, V, L, base.rgb, metallic, a, F0) * sunLight * (u_Frame[32].w > 1.5 ? 1.0 : ShadowFactor(v_World, Ng, L));

    // Ay ışığı (HLSL ile aynı).
    if (u_Frame[32].w > 0.5)
    {
        vec3 M = normalize(u_Frame[32].xyz);
        vec3 moonLight = u_Frame[33].rgb;
        if (atmo.on > 0.5) { Atmo am = atmo; am.sunDir = M; moonLight *= AtmoSunTransmittance(am, v_World); }
        color += Brdf(N, V, M, base.rgb, metallic, a, F0) * moonLight * (u_Frame[32].w > 1.5 ? ShadowFactor(v_World, Ng, M) : 1.0);
    }

    int count = int(u_Frame[10].w + 0.5);
    for (int i = 0; i < 8; ++i)
    {
        if (i >= count) break;
        vec4 pl = u_Frame[16 + i * 2];
        vec3 toLight = pl.xyz - v_World;
        float dist2 = max(dot(toLight, toLight), 1e-4);
        float ratio = dist2 / max(pl.w * pl.w, 1e-6);
        float window = clamp(1.0 - ratio * ratio, 0.0, 1.0);
        float atten = window * window / dist2;
        color += Brdf(N, V, toLight * inversesqrt(dist2), base.rgb, metallic, a, F0) * u_Frame[17 + i * 2].rgb * atten;
    }

    // YAKLAŞIK YÖNTEM: yarıküre ortam ışığı (gök / zemin)
    float NoV = max(dot(N, V), 1e-4);
    vec3 R = reflect(-V, N);
    vec3 hemiN = mix(u_Frame[12].rgb, u_Frame[11].rgb, N.y * 0.5 + 0.5);
    vec3 hemiR = mix(u_Frame[12].rgb, u_Frame[11].rgb, R.y * 0.5 + 0.5);
    if (u_Frame[45].y > 0.5)
    {
        hemiN = ShIrradiance(N) * (1.0 / 3.1415927);
        hemiR = EnvSpecular(R, roughness);
    }
    vec3 ambient = hemiN * base.rgb * (1.0 - metallic) + hemiR * EnvBrdfApprox(F0, roughness, NoV);
    color += ambient * occlusion + emissive;
    color = mix(color, cloudColor, cloudAlpha);

    if (u_Frame[14].w > 0.0)
    {
        float vis = exp(-u_Frame[14].w * length(u_Frame[8].xyz - v_World));
        color = mix(u_Frame[14].rgb, color, vis);
    }
    if (atmo.on > 0.5)
    {
        vec3 toP = v_World - u_Frame[8].xyz;
        float dist = length(toP);
        vec3 atmoT;
        vec3 atmoIn;
        if (u_Frame[56].w > 0.5) atmoIn = AerialRead(atmo, toP / max(dist, 1e-6), dist, atmoT);
        else atmoIn = AtmoScatter(atmo, u_Frame[8].xyz, toP / max(dist, 1e-6), dist, atmoT);
        color = color * atmoT + atmoIn * (u_Data[14].x > 0.5 ? base.a : 1.0);
        if (u_Frame[50].w > 0.5)
        {
            vec4 cloud = CloudInFront(gl_FragCoord.xy, dist);
            color = color * cloud.a + cloud.rgb * (u_Data[14].x > 0.5 ? base.a : 1.0);
        }
    }
    if (u_Frame[45].x > 0.5) color *= exp2(texelFetch(u_Exposure, ivec2(0, 0), 0).r);
    color = min(color, vec3(6.0e4));   // RGBA16F üst sınırı
    float alpha = base.a;
    if (u_Data[14].x > 0.5) alpha = 1.0 - (1.0 - base.a) * (1.0 - F_Schlick(NoV, F0).g);
    FragColor = vec4(color, alpha);
}
)glsl";

        // Tanım #version satırından hemen sonra gelmelidir.
        auto withDefine = [&](const char* source) {
            std::string s = source;
            const size_t eol = s.find('\n') + 1;
            s.insert(eol, std::string(lodChunk ? "#define OBJECT_NORMALS 1\n#define GEOMORPH 1\n" : "#define OBJECT_NORMALS 0\n#define GEOMORPH 0\n")
                + (instanced ? "#define INSTANCED 1\n" : "#define INSTANCED 0\n") + "#define DETAIL 1\n");
            if (instanced) s.replace(0, eol, "#version 430 core\n");   // SSBO
            return s;
        };
        // Parça shader'ı: atmosfer kütüphanesi #version'dan sonra (HLSL tür adları makroyla).
        std::string fragmentSource = WithAerialRead(WithCloudRead(fragment));
        fragmentSource.insert(fragmentSource.find('\n') + 1, std::string(AtmosphereGlslPrelude()) + CloudGlslPrelude() + AtmosphereGlslLut() + AtmosphereLibrarySource());
        return { ShaderLanguage::GLSL, withDefine(vertex), withDefine(fragmentSource.c_str()),
            instanced ? "PBR Surface Shader, instanced (GLSL)" : lodChunk ? "PBR Surface Shader, LOD chunk (GLSL)" : "PBR Surface Shader (GLSL)" };
    }

    // Gölge haritası derinlik geçişi: d[0..3] = ışık görüş-izdüşüm × model. Renk çıkışı yoktur.
    // geomorph = true: LOD öbeği (LitVertexChunkLayout), köşe = konum + morph farkı × d[13].x (yüzeyle aynı şekil).
    inline ShaderDescription CreateShadowShaderHLSL(bool geomorph = false, bool instanced = false)
    {
        static const std::string vertex = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
struct VSInput
{
    float3 Position : POSITION;
#if GEOMORPH
    float3 Morph : TEXCOORD2;
#endif
#if INSTANCED
    uint Instance : SV_InstanceID;
#endif
};
#if INSTANCED
StructuredBuffer<float4> Instances : register(t0);   // örnek başına 3 (PbrRenderer.h, InstanceFloats)
float3 Rotate(float4 q, float3 v) { return v + 2.0f * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
#endif
float4 VSMain(VSInput input) : SV_POSITION
{
    float4x4 mvp = float4x4(d[0], d[1], d[2], d[3]);
    float3 position = input.Position;
#if GEOMORPH
    position += input.Morph * d[13].x;
#endif
#if INSTANCED
    uint slot = ((uint)d[13].x + input.Instance) * 3u;
    position = Instances[slot].xyz + Rotate(Instances[slot + 1u], position) * Instances[slot].w;
#endif
    float4 p = mul(float4(position, 1.0f), mvp);
    p.z = p.z * 0.5f + p.w * 0.5f;
    return p;
}
)hlsl";
        static const std::string pixel = R"hlsl(
void PSMain() {}
)hlsl";
        const std::string define = std::string(geomorph ? "#define GEOMORPH 1\n" : "#define GEOMORPH 0\n")
            + (instanced ? "#define INSTANCED 1\n" : "#define INSTANCED 0\n");
        return { ShaderLanguage::HLSL, define + vertex, define + pixel,
            geomorph ? "Shadow Depth Shader, LOD chunk (HLSL)" : "Shadow Depth Shader (HLSL)" };
    }

    inline ShaderDescription CreateShadowShaderGLSL(bool geomorph = false, bool instanced = false)
    {
        static const char* vertexBody = R"glsl(
layout(location = 0) in vec3 a_Position;
#if GEOMORPH
layout(location = 4) in vec3 a_Morph;
#endif
#if INSTANCED
layout(std430, binding = 0) readonly buffer InstanceData { vec4 Instances[]; };
vec3 Rotate(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
#endif
uniform vec4 u_Data[16];
void main()
{
    mat4 mvp = mat4(u_Data[0], u_Data[1], u_Data[2], u_Data[3]);
    vec3 position = a_Position;
#if GEOMORPH
    position += a_Morph * u_Data[13].x;
#endif
#if INSTANCED
    int slot = (int(u_Data[13].x) + gl_InstanceID) * 3;
    position = Instances[slot].xyz + Rotate(Instances[slot + 1], position) * Instances[slot].w;
#endif
    gl_Position = mvp * vec4(position, 1.0);
}
)glsl";
        const std::string vertex = std::string(instanced ? "#version 430 core\n#define INSTANCED 1\n" : "#version 330 core\n#define INSTANCED 0\n")
            + (geomorph ? "#define GEOMORPH 1" : "#define GEOMORPH 0") + vertexBody;
        static const char* fragment = R"glsl(#version 330 core
void main() {}
)glsl";
        return { ShaderLanguage::GLSL, vertex, fragment, geomorph ? "Shadow Depth Shader, LOD chunk (GLSL)" : "Shadow Depth Shader (GLSL)" };
    }
}

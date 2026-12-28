#pragma once

// Atmosfer saçılması (gök cismine bağlı AtmosphereComponent): tek saçılmalı Rayleigh + Mie.
//
// Yöntem ve kaynaklar:
//  - Işınım integrali: Nishita, Sirai, Tadamura, Nakamae 1993, "Display of the Earth Taking into Account Atmospheric
//    Scattering", SIGGRAPH '93. Kameradan P_b'ye giden ışın boyunca
//      L_in = E_güneş ∫ [βR ρR(h) PR(θ) + βM ρM(h) PM(θ)] · e^{−τ(P_c→P) − τ(P→güneş)} ds,
//      T    = e^{−τ(P_c→P_b)},   τ = βR ∫ρR ds + βM,sönüm ∫ρM ds,   ρ(h) = e^{−h/H}.
//    Kameradan giden ışın orta nokta kuralıyla 24 örnekle sayısal alınır. Noktadan güneşe geçirgenlik e^{−τ(P→güneş)}
//    önceden hesaplanmış tablodan okunur (Bruneton & Neyret 2008, "Precomputed Atmospheric Scattering"; tablo
//    düzeni ve (r, μ) ↔ (u, v) eşlemesi Bruneton 2017 başvuru uygulaması, GetTransmittanceTextureUvFromRMu).
//    Güneşe giden ışın gezegene çarparsa o noktaya doğrudan güneş ışığı ulaşmaz (gezegenin gölgesi).
//    YAKLAŞIK YÖNTEM (kullanıcı onaylı, 2026-12-15): tablo küresel gezegen varsayar; elipsoit cisimde nokta, elipsoit
//    yüksekliği h korunarak ekvator yarıçaplı küreye taşınır (r = a + h). Güneş yolundaki eğrilik farkı en çok
//    %0,34 (Dünya basıklığı); kameradan gelen ışın ve yoğunluklar elipsoide göre kesindir.
//  - Faz fonksiyonları: Rayleigh PR = 3/(16π)(1 + μ²); Mie: Cornette & Shanks 1992 (Nishita'nın kullandığı biçim)
//      PM = 3/(8π) · (1 − g²)(1 + μ²) / ((2 + g²)(1 + g² − 2gμ)^{3/2}).
//  - Çizim yapısı: O'Neil 2005, "Accurate Atmospheric Scattering", GPU Gems 2 böl. 16: yer için yüzey shader'ında
//    havadan perspektif (L·T + L_in, "GroundFromSpace"), gökyüzü için ayrı geçiş ("SkyFromSpace"). Burada gökyüzü
//    yıldızlardan sonra tam ekran iki geçiştir: önce arka plan T ile çarpılır (Multiply), sonra L_in eklenir; önde duran
//    nesneler sonra çizilip kendi havadan perspektiflerini alır (derinlik tamponu gerekmez).
//  - Yükseklik cismin elipsoidine göre: r_e(ψ) = ab / √((b cos ψ)² + (a sin ψ)²) (ψ: kutup eksenine göre enlem).
//  - Işın–küre kesişimi sayısal olarak kararlı biçimde: Haines, Günther, Akenine-Möller 2019, "Precision Improvements
//    for Ray/Sphere Intersection", Ray Tracing Gems böl. 7 (h = R² − |o − b d|², q = −b − sgn(b)√h).
//
// Parametre düzeni (5 × vec4; yüzeyde kare sabitleri f[40..44], gökyüzü geçişinde çizim sabitleri d[5..9]):
//   A0 = merkez (çizim uzayı), w = açık (1)        A1 = (a ekvator, b kutup, üst sınır yarıçapı, H_R)
//   A2 = (H_M, g, βM saçılma, βM sönüm)             A3 = βR (rgb)            A4 = kutup ekseni (birim, çizim uzayı)
// Güneş yönü ve ışınımı: yüzeyde f[9], f[10]; gökyüzü geçişinde d[10], d[11].
// Geçirgenlik tablosu: ATMO_LUT(uv) makrosuyla okunur (yüzeyde t9 / u_AtmoLut, gökyüzü geçişinde t3 / u_Tex3).

#include "../RenderCore/Resources.h"

#include <string>

namespace Nebula::Pbr
{
    // İki dilde ortak gövde. HLSL'de doğrudan, GLSL'de AtmosphereGlslPrelude ile derlenir.
    inline const char* AtmosphereLibrarySource()
    {
        return R"atmo(
#define ATMO_PI 3.14159265
#define ATMO_LUT_W 256.0
#define ATMO_LUT_H 64.0
struct Atmo
{
    float3 c; float on;
    float a; float b; float top; float hr;
    float hm; float g; float bMs; float bMe;
    float3 bR;
    float3 pole;
    float3 sunDir;
    float3 sun;
};

// Elipsoid yarıçapı n yönünde (n birim, merkezden).
float AtmoSurfaceRadius(Atmo A, float3 n)
{
    float s = dot(n, A.pole);
    float c2 = max(1.0 - s * s, 0.0);
    return A.a * A.b / sqrt(A.b * A.b * c2 + A.a * A.a * s * s);
}

// Merkezli R küresi ile o + t d (d birim): kararlı kesişim (Ray Tracing Gems böl. 7).
bool AtmoRaySphere(float3 o, float3 d, float R, out float t0, out float t1)
{
    t0 = 0.0; t1 = 0.0;
    float b = dot(o, d);
    float3 q = o - b * d;
    float ql = length(q);
    float h = (R - ql) * (R + ql);
    if (h < 0.0) return false;
    h = sqrt(h);
    float ol = length(o);
    float c = (ol - R) * (ol + R);
    float qq = -b - (b >= 0.0 ? 1.0 : -1.0) * h;
    if (abs(qq) < 1e-6) { t0 = -b; t1 = -b; return true; }
    float u = c / qq, v = qq;
    t0 = min(u, v); t1 = max(u, v);
    return true;
}

float2 AtmoDensity(Atmo A, float3 p)
{
    float3 v = p - A.c;
    float r = length(v);
    float h = max(r - AtmoSurfaceRadius(A, v / max(r, 1.0)), 0.0);
    return float2(exp(-h / A.hr), exp(-h / A.hm));
}

float3 AtmoExtinction(Atmo A, float2 od) { return exp(-(A.bR * od.x + A.bMe * od.y)); }

// Bir noktaya ulaşan güneş ışığının geçirgenliği: tablodan (Bruneton 2017 eşlemesi). Yarıçap farkları
// (r − b)(r + b) biçiminde yazılır: r² − b² float'ta sıfıra yakın değerde basamak kaybeder.
float3 AtmoSunTransmittance(Atmo A, float3 p)
{
    float3 v = p - A.c;
    float rl = length(v);
    float3 up = v / max(rl, 1.0);
    float h = max(rl - AtmoSurfaceRadius(A, up), 0.0);   // elipsoit yüksekliği (yaklaşık yöntem: r = a + h)
    float b = A.a;
    float r = b + h;
    float mu = dot(up, A.sunDir);
    // Işın gezegene çarpar ⇔ μ < 0 ve r²μ² ≥ r² − b² = h(2b + h) (ışın–küre ayırtacı ≥ 0; Bruneton 2017,
    // RayIntersectsGround).
    if (mu < 0.0 && r * r * mu * mu >= h * (2.0 * b + h)) return float3(0.0, 0.0, 0.0);
    float ht = A.top - b;
    float H = sqrt(ht * (2.0 * b + ht));
    float rho = sqrt(h * (2.0 * b + h));
    float disc = (A.top - r) * (A.top + r) + r * r * mu * mu;
    float d = mu > 0.0 ? (A.top - r) * (A.top + r) / (r * mu + sqrt(disc)) : -r * mu + sqrt(disc);
    float dMin = A.top - r, dMax = rho + H;
    float xMu = (d - dMin) / max(dMax - dMin, 1e-3);
    float xR = rho / H;
    float2 uv = float2(0.5 / ATMO_LUT_W + xMu * (1.0 - 1.0 / ATMO_LUT_W), 0.5 / ATMO_LUT_H + xR * (1.0 - 1.0 / ATMO_LUT_H));
    return ATMO_LUT(uv);
}

// Faz işlevleri: Rayleigh ve Mie toplamlarından (∫ geçirgenlik · güneş · ρ ds) içe saçılan ışınım.
float3 AtmoPhase(Atmo A, float3 d, float3 sumR, float3 sumM)
{
    float mu = dot(d, A.sunDir);
    float pr = 3.0 / (16.0 * ATMO_PI) * (1.0 + mu * mu);
    float g2 = A.g * A.g;
    float pm = 3.0 / (8.0 * ATMO_PI) * (1.0 - g2) * (1.0 + mu * mu) / ((2.0 + g2) * pow(max(1.0 + g2 - 2.0 * A.g * mu, 1e-4), 1.5));
    return A.sun * (sumR * A.bR * pr + sumM * (A.bMs * pm));
}

// o'dan d yönünde tEnd'e kadar: içe saçılan ışınım (dönüş) ve geçirgenlik T.
float3 AtmoScatter(Atmo A, float3 o, float3 d, float tEnd, out float3 T)
{
    T = float3(1.0, 1.0, 1.0);
    float t0, t1;
    if (!AtmoRaySphere(o - A.c, d, A.top, t0, t1)) return float3(0.0, 0.0, 0.0);
    t0 = max(t0, 0.0);
    t1 = min(t1, tEnd);
    if (t1 <= t0) return float3(0.0, 0.0, 0.0);
    const int N = 24;
    float ds = (t1 - t0) / float(N);
    float2 od = float2(0.0, 0.0);
    float3 sumR = float3(0.0, 0.0, 0.0), sumM = float3(0.0, 0.0, 0.0);
    for (int i = 0; i < N; ++i)
    {
        float3 p = o + d * (t0 + (float(i) + 0.5) * ds);
        float2 rho = AtmoDensity(A, p);
        float2 odHere = od + rho * (0.5 * ds);   // kameradan bu noktaya (orta nokta)
        od += rho * ds;
        float3 att = AtmoExtinction(A, odHere) * AtmoSunTransmittance(A, p);
        sumR += att * (rho.x * ds);
        sumM += att * (rho.y * ds);
    }
    T = AtmoExtinction(A, od);
    return AtmoPhase(A, d, sumR, sumM);
}

// Gökyüzü ışını gezegene çarpıyorsa çarpma uzaklığı (elipsoide en yakın yaklaşım noktasındaki yarıçapla), yoksa çok büyük.
float AtmoGroundDistance(Atmo A, float3 o, float3 d)
{
    float3 v = o - A.c;
    float b = dot(v, d);
    float3 q = v - b * d;
    float ql = length(q);
    float R = AtmoSurfaceRadius(A, q / max(ql, 1.0));
    float t0, t1;
    if (!AtmoRaySphere(v, d, R, t0, t1) || t1 <= 0.0) return 1e30;
    return t0 > 0.0 ? t0 : 1e30;
}

Atmo AtmoLoad(float4 a0, float4 a1, float4 a2, float4 a3, float4 a4, float3 sunDir, float3 sun)
{
    Atmo A;
    A.c = a0.xyz; A.on = a0.w;
    A.a = a1.x; A.b = a1.y; A.top = a1.z; A.hr = a1.w;
    A.hm = a2.x; A.g = a2.y; A.bMs = a2.z; A.bMe = a2.w;
    A.bR = a3.xyz;
    A.pole = a4.xyz;
    A.sunDir = sunDir;
    A.sun = sun;
    return A;
}
)atmo";
    }

    // Yüzey shader'ında tablo bildirimi (kare dokusu yuvası 9).
    inline const char* AtmosphereHlslLut()
    {
        return "Texture2D AtmoLutTex : register(t9);\nSamplerState AtmoLutSampler : register(s0);\n"
               "#define ATMO_LUT(uv) AtmoLutTex.SampleLevel(AtmoLutSampler, uv, 0).rgb\n";
    }
    inline const char* AtmosphereGlslLut()
    {
        return "uniform sampler2D u_AtmoLut;\n#define ATMO_LUT(uv) textureLod(u_AtmoLut, uv, 0.0).rgb\n";
    }

    // Tablo boyutu (shader'daki ATMO_LUT_W/H ile aynı; Bruneton 2017 başvuru değerleri).
    constexpr int AtmosphereLutWidth = 256;
    constexpr int AtmosphereLutHeight = 64;

    // GLSL'de HLSL tür adları.
    inline const char* AtmosphereGlslPrelude()
    {
        return "#define float2 vec2\n#define float3 vec3\n#define float4 vec4\n";
    }

    // Gökyüzü geçişi (tam ekran). Çizim sabitleri:
    //   0..3 köşe ışınları (çizim uzayı, birim olmayan; NDC (−1,−1), (1,−1), (−1,1), (1,1)), 4 = kamera, w = kip
    //   (0: geçirgenlik, Multiply ile; 1: içe saçılma, Additive ile), 5..9 atmosfer (A0..A4), 10 güneş yönü, 11 ışınım,
    //   12.x = ön pozlama var (girdi 0: pozlama değeri, r = log2 E; içe saçılma E ile çarpılır, geçirgenlik çarpılmaz),
    //   13, 14.xy = bulut görüntüsü (girdi 1; CloudShaders.h CloudReadSource CK(0), CK(4)),
    //   havadan perspektif tablosu (girdi 2; AerialShaders.h AE(0..3), AE(1).w = açık): AE(0) = 0..3'ün w'leri, AE(1) = 15,
    //   AE(2) = (4.w, 10.w, 11.w, 12.y), AE(3) = (12.z, 12.w, 14.z, 14.w). Tablo kapalıysa ışın pikselde yürünür.
    inline ShaderDescription CreateAtmosphereSkyShader(bool hlsl, const std::string& cloudRead, const std::string& aerialRead)
    {
        ShaderDescription d;
        d.usesVertexInput = false;
        d.debugName = hlsl ? "Atmosphere Sky (HLSL)" : "Atmosphere Sky (GLSL)";
        if (hlsl)
        {
            d.language = ShaderLanguage::HLSL;
            const std::string common = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
Texture2D t0 : register(t0);
Texture2D CloudLayerTex : register(t1);
struct VSOutput { float4 Position : SV_POSITION; float2 UV : TEXCOORD0; };
VSOutput VSMain(uint id : SV_VertexID)
{
    float2 p = float2((id << 1) & 2, id & 2);
    VSOutput o;
    o.Position = float4(p * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    o.UV = p;
    return o;
}
)hlsl";
            d.vertexSource = common;
            d.fragmentOrPixelSource = common + "Texture2D AtmoLutTex : register(t3);\nSamplerState AtmoLutSampler : register(s0);\n"
                "#define ATMO_LUT(uv) AtmoLutTex.SampleLevel(AtmoLutSampler, uv, 0).rgb\n"
                "#define LOOP [loop]\n#define CLOUD_LOAD(x, y) CloudLayerTex.Load(int3(int(x), int(y), 0))\n#define CK(i) d[13 + (i) / 4]\n"
                "Texture2D AerialTex : register(t2);\n#define AERIAL_TEX(uv) AerialTex.SampleLevel(AtmoLutSampler, uv, 0)\n"
                "float4 AE(int i) { return i == 0 ? float4(d[0].w, d[1].w, d[2].w, d[3].w) : i == 1 ? d[15] : i == 2 ? float4(d[4].w, d[10].w, d[11].w, d[12].y) : float4(d[12].z, d[12].w, d[14].z, d[14].w); }\n"
                + AtmosphereLibrarySource() + cloudRead + aerialRead + R"hlsl(
// Tek geçiş, çift kaynaklı karışım: içe saçılan ışık + hedef × geçirgenlik.
struct SkyOutput { float4 Light : SV_Target0; float4 Transmittance : SV_Target1; };
SkyOutput PSMain(VSOutput input)
{
    // HLSL tam ekran üçgeni: UV (0,0) sol üst = NDC (−1, 1).
    float2 ndc = float2(input.UV.x * 2.0f - 1.0f, 1.0f - input.UV.y * 2.0f);
    float2 w = ndc * 0.5f + 0.5f;
    float3 ray = lerp(lerp(d[0].xyz, d[1].xyz, w.x), lerp(d[2].xyz, d[3].xyz, w.x), w.y);
    float3 dir = normalize(ray);
    Atmo A = AtmoLoad(d[5], d[6], d[7], d[8], d[9], normalize(d[10].xyz), d[11].rgb);
    float3 T;
    float3 L;
    float ground = AtmoGroundDistance(A, d[4].xyz, dir);
    [branch] if (d[15].w > 0.5f) L = AerialRead(A, dir, ground, T);
    else L = AtmoScatter(A, d[4].xyz, dir, ground, T);
    if (d[13].w > 0.5f)
    {
        float4 cloud = CloudInFront(input.Position.xy, 1.0e30f);
        L = L * cloud.a + cloud.rgb;
        T *= cloud.a;
    }
    if (d[12].x > 0.5f) L *= exp2(t0.Load(int3(0, 0, 0)).r);
    SkyOutput o;
    o.Light = float4(L, 1.0f);
    o.Transmittance = float4(T, 1.0f);
    return o;
}
)hlsl";
        }
        else
        {
            d.language = ShaderLanguage::GLSL;
            d.vertexSource = R"glsl(#version 330 core
out vec2 v_UV;
void main()
{
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    v_UV = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";
            d.fragmentOrPixelSource = std::string("#version 330 core\n") + AtmosphereGlslPrelude() + R"glsl(
in vec2 v_UV;
layout(location = 0, index = 0) out vec4 FragLight;
layout(location = 0, index = 1) out vec4 FragTransmittance;
uniform vec4 u_Data[16];
uniform sampler2D u_Tex3;
uniform sampler2D u_Tex0;
uniform sampler2D u_Tex1;
uniform sampler2D u_Tex2;
#define AERIAL_TEX(uv) textureLod(u_Tex2, uv, 0.0)
vec4 AE(int i) { return i == 0 ? vec4(u_Data[0].w, u_Data[1].w, u_Data[2].w, u_Data[3].w) : i == 1 ? u_Data[15] : i == 2 ? vec4(u_Data[4].w, u_Data[10].w, u_Data[11].w, u_Data[12].y) : vec4(u_Data[12].z, u_Data[12].w, u_Data[14].z, u_Data[14].w); }
#define CLOUD_LOAD(x, y) texelFetch(u_Tex1, ivec2(int(x), int(y)), 0)
#define CK(i) u_Data[13 + (i) / 4]
#define ATMO_LUT(uv) textureLod(u_Tex3, uv, 0.0).rgb
)glsl" + AtmosphereLibrarySource() + cloudRead + aerialRead + R"glsl(
void main()
{
    // GLSL tam ekran üçgeni: UV (0,0) = NDC (−1, −1).
    vec2 w = v_UV;
    vec3 ray = mix(mix(u_Data[0].xyz, u_Data[1].xyz, w.x), mix(u_Data[2].xyz, u_Data[3].xyz, w.x), w.y);
    vec3 dir = normalize(ray);
    Atmo A = AtmoLoad(u_Data[5], u_Data[6], u_Data[7], u_Data[8], u_Data[9], normalize(u_Data[10].xyz), u_Data[11].rgb);
    vec3 T;
    vec3 L;
    float ground = AtmoGroundDistance(A, u_Data[4].xyz, dir);
    if (u_Data[15].w > 0.5) L = AerialRead(A, dir, ground, T);
    else L = AtmoScatter(A, u_Data[4].xyz, dir, ground, T);
    if (u_Data[13].w > 0.5)
    {
        vec4 cloud = CloudInFront(gl_FragCoord.xy, 1.0e30);
        L = L * cloud.a + cloud.rgb;
        T *= cloud.a;
    }
    if (u_Data[12].x > 0.5) L *= exp2(texelFetch(u_Tex0, ivec2(0, 0), 0).r);
    FragLight = vec4(L, 1.0);
    FragTransmittance = vec4(T, 1.0);
}
)glsl";
        }
        return d;
    }
}

#include "BlackHoleRenderer.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace Nebula
{
    namespace
    {
        // Sabit düzeni (vec4 indeksleri):
        //   0: x = r, y = θ, z = φ (kameranın Boyer-Lindquist koordinatları), w = tan(FOV/2)
        //   1: xyz = ileri yön (ZAMO çerçevesinde r̂, θ̂, φ̂ bileşenleri), w = en/boy oranı
        //   2: xyz = sağ yön (ZAMO), w = adım ölçeği       3: xyz = yukarı yön (ZAMO), w = en fazla adım
        //   4: x = disk iç, y = disk dış, z = tepe sıcaklık (K), w = disk parlaklık ölçeği (1 / Y(T_tepe))
        //   5: x = en yüksek Page-Thorne akısı, y = frekans kayması (1/0), z = disk göster (1/0), w = damalı gök (1/0)
        //   6: x = yıldız parlaklığı, y = kaçış yarıçapı, z = piksel açısı (rad), w = spin a
        //   7: Page-Thorne: x0 = sqrt(r_iç), x1, x2, x3 = x³ - 3x + 2a = 0 kökleri
        //   8: x = akı formülündeki a (a = 0 tekilliğinden kaçınmak için |a| >= 1e-4), y = olay ufku r+

        // HLSL ve GLSL'de ortak fizik gövdesi; dil farkları önekteki makrolarla kapatılır.
        const char* SharedBody = R"src(
#define PI 3.14159265

// ---------- Renk: Planck tayfı -> CIE XYZ -> doğrusal sRGB ----------
// CIE 1931 2° renk eşleme fonksiyonları, Wyman, Sloan & Shirley 2013 çok-loblu Gauss yaklaşımı.
float Lobe(float x, float mu, float s1, float s2)
{
    float s = x < mu ? s1 : s2;
    float t = (x - mu) / s;
    return exp(-0.5 * t * t);
}

float3 Cmf(float l)
{
    return float3(
        1.056 * Lobe(l, 599.8, 37.9, 31.0) + 0.362 * Lobe(l, 442.0, 16.0, 26.7) - 0.065 * Lobe(l, 501.1, 20.4, 26.2),
        0.821 * Lobe(l, 568.8, 46.9, 40.5) + 0.286 * Lobe(l, 530.9, 16.3, 31.1),
        1.217 * Lobe(l, 437.0, 11.8, 36.0) + 0.681 * Lobe(l, 459.0, 26.0, 13.8));
}

// Planck: B_λ ∝ λ^-5 / (exp(c2 / (λT)) - 1), c2 = hc/k = 14387.77 μm·K. 380-780 nm, 10 nm adım.
float3 BlackbodyXYZ(float T)
{
    float3 xyz = float3(0.0, 0.0, 0.0);
    for (int i = 0; i < 41; ++i)
    {
        float l = 380.0 + 10.0 * float(i);
        float um = l * 0.001;
        float b = 1.0 / (pow(um, 5.0) * (exp(14387.77 / (um * max(T, 100.0))) - 1.0));
        xyz += b * Cmf(l);
    }
    return xyz * 10.0;
}

float3 XyzToLinearSrgb(float3 c) // IEC 61966-2-1, D65
{
    float3 rgb = float3(
         3.2406 * c.x - 1.5372 * c.y - 0.4986 * c.z,
        -0.9689 * c.x + 1.8758 * c.y + 0.0415 * c.z,
         0.0557 * c.x - 0.2040 * c.y + 1.0570 * c.z);
    return max(rgb, float3(0.0, 0.0, 0.0)); // gamut dışı negatifler kırpılır
}

// ---------- İnce disk: Page & Thorne 1974, Kerr (M = 1), x = sqrt(r) ----------
// F(r) ∝ [x - x0 - (3/2) a ln(x/x0) - Σ_i 3 (x_i - a)² / (x_i (x_i - x_j)(x_i - x_k)) ln((x - x_i)/(x0 - x_i))]
//        / (x^4 (x³ - 3x + 2a))
float PageThorneFlux(float r)
{
    float a = D(8).x;
    float x = sqrt(r);
    float x0 = D(7).x, x1 = D(7).y, x2 = D(7).z, x3 = D(7).w;
    float bracket = x - x0 - 1.5 * a * log(x / x0)
        - 3.0 * (x1 - a) * (x1 - a) / (x1 * (x1 - x2) * (x1 - x3)) * log((x - x1) / (x0 - x1))
        - 3.0 * (x2 - a) * (x2 - a) / (x2 * (x2 - x1) * (x2 - x3)) * log((x - x2) / (x0 - x2))
        - 3.0 * (x3 - a) * (x3 - a) / (x3 * (x3 - x1) * (x3 - x2)) * log((x - x3) / (x0 - x3));
    return max(bracket, 0.0) / (x * x * x * x * (x * x * x - 3.0 * x + 2.0 * a));
}

// ---------- Gökyüzü ----------
uint Pcg(uint v)
{
    uint state = v * 747796405u + 2891336453u;
    uint word = ((state >> ((state >> 28u) + 4u)) ^ state) * 277803737u;
    return (word >> 22u) ^ word;
}

float Rand(inout uint s)
{
    s = Pcg(s);
    return float(s & 16777215u) / 16777216.0;
}

// Yıldız alanı: küp yüzlerine bölünmüş ızgaranın her hücresinde en fazla bir yıldız (Gauss görüntü).
float3 StarField(float3 dir, float pixelAngle)
{
    float3 a = abs(dir);
    float face;
    float2 uv;
    if (a.x >= a.y && a.x >= a.z) { face = dir.x > 0.0 ? 0.0 : 1.0; uv = dir.yz / a.x; }
    else if (a.y >= a.z)          { face = dir.y > 0.0 ? 2.0 : 3.0; uv = dir.xz / a.y; }
    else                          { face = dir.z > 0.0 ? 4.0 : 5.0; uv = dir.xy / a.z; }

    const float N = 150.0;
    float2 g = (uv * 0.5 + 0.5) * N;
    float2 cell = floor(g);
    float2 f = g - cell;
    uint seed = Pcg(uint(face) * 73856093u ^ uint(cell.x) * 19349663u ^ uint(cell.y) * 83492791u);
    if (Rand(seed) > 0.12) return float3(0.0, 0.0, 0.0);

    float2 sp = float2(0.2, 0.2) + 0.6 * float2(Rand(seed), Rand(seed));
    float dist = length(f - sp) * (2.0 / N);     // küp yüzü koordinatında açısal uzaklık (radyan)
    float sigma = max(pixelAngle * 0.7, 1e-5);
    float magnitude = 0.05 + 3.0 * pow(Rand(seed), 12.0);  // çoğu sönük, az sayıda parlak yıldız
    float temperature = 3000.0 + 9000.0 * Rand(seed);
    if (dist > 4.0 * sigma) return float3(0.0, 0.0, 0.0);

    float3 rgb = XyzToLinearSrgb(BlackbodyXYZ(temperature));
    rgb /= max(dot(rgb, float3(0.2126, 0.7152, 0.0722)), 1e-6);
    return rgb * magnitude * exp(-0.5 * dist * dist / (sigma * sigma));
}

float3 Sky(float3 dir, float pixelAngle, float brightness, bool checker)
{
    if (checker)
    {
        float lon = atan2(dir.z, dir.x);
        float lat = asin(clamp(dir.y, -1.0, 1.0));
        float c = frac((floor(lon * 6.0 / PI) + floor(lat * 6.0 / PI)) * 0.5) * 2.0;
        return lerp(float3(0.015, 0.015, 0.025), float3(0.12, 0.13, 0.18), c) * brightness;
    }
    return StarField(dir, pixelAngle) * brightness;
}

// ---------- Kerr boş jeodezikleri (Hamilton biçimi, James ve ark. 2015, A.15) ----------
// Durum: X = (r, θ, φ), P = (p_r, p_θ); korunanlar: b = L/E, a. E = 1.
//   ρ² = r² + a² cos²θ,  Δ = r² - 2r + a²,  P = r² + a² - a b,  W = (b - a)² + cos²θ (b²/sin²θ - a²)
//   G  = -Δ p_r² - p_θ² + P²/Δ - W,   H_D = G / (2ρ²)
//   dr/dλ = Δ p_r / ρ²,  dθ/dλ = p_θ / ρ²,  dφ/dλ = (a P/Δ + (b - a) + b cos²θ / sin²θ) / ρ²
//   dp_r/dλ = ∂H_D/∂r,   dp_θ/dλ = ∂H_D/∂θ
void KerrDerivatives(float3 X, float2 P, float a, float b, out float3 dX, out float2 dP)
{
    float r = X.x;
    float s = sin(X.y);
    float c = cos(X.y);
    s = abs(s) < 1e-5 ? (s < 0.0 ? -1e-5 : 1e-5) : s;   // kutup üzerinde 0/0'dan kaçın
    float r2 = r * r, a2 = a * a, c2 = c * c, s2 = s * s;
    float rho2 = r2 + a2 * c2;
    float delta = r2 - 2.0 * r + a2;
    float Pr = r2 + a2 - a * b;
    float W = (b - a) * (b - a) + c2 * (b * b / s2 - a2);
    float G = -delta * P.x * P.x - P.y * P.y + Pr * Pr / delta - W;

    dX.x = delta * P.x / rho2;
    dX.y = P.y / rho2;
    dX.z = (a * Pr / delta + (b - a) + b * c2 / s2) / rho2;

    float dDelta = 2.0 * r - 2.0;
    float dGdr = -dDelta * P.x * P.x + (4.0 * r * Pr * delta - Pr * Pr * dDelta) / (delta * delta);
    float dGdth = 2.0 * c * b * b / (s2 * s) - 2.0 * a2 * c * s;
    float inv2rho2 = 0.5 / rho2;
    dP.x = dGdr * inv2rho2 - G * r / (rho2 * rho2);
    dP.y = dGdth * inv2rho2 + G * a2 * c * s / (rho2 * rho2);
}

float3 Trace(float2 ndc)
{
    float a = D(6).w;
    float3 X = D(0).xyz;

    // Bakış yönü ZAMO çerçevesinde; gelen fotonun yayılma yönü bunun tersidir.
    float3 look = normalize(D(1).xyz + ndc.x * D(0).w * D(1).w * D(2).xyz + ndc.y * D(0).w * D(3).xyz);
    float3 n = -look;

    // ZAMO yerel yönünden korunan niceliklere (James ve ark. 2015, A.9-A.11)
    float r = X.x;
    float s = sin(X.y), c = cos(X.y);
    float r2 = r * r, a2 = a * a;
    float rho2 = r2 + a2 * c * c;
    float delta = r2 - 2.0 * r + a2;
    float sig2 = (r2 + a2) * (r2 + a2) - a2 * delta * s * s;
    float alpha = sqrt(rho2 * delta / sig2);   // gecikme (lapse) fonksiyonu
    float omega = 2.0 * a * r / sig2;          // çerçeve sürüklenmesi açısal hızı
    float varpi = sqrt(sig2 / rho2) * s;       // silindirik yarıçap
    float EF = 1.0 / (alpha + omega * varpi * n.z);   // ZAMO'nun ölçtüğü foton enerjisi (E = 1)
    float2 P = float2(EF * sqrt(rho2 / delta) * n.x, EF * sqrt(rho2) * n.y);
    float b = EF * varpi * n.z;

    float stepScale = D(2).w;
    int maxSteps = int(D(3).w);
    float rin = D(4).x;
    float rout = D(4).y;
    bool showDisk = D(5).z > 0.5;
    float rEscape = D(6).y;
    float rH = D(8).y;
    float skyGain = EF * EF * EF * EF;   // gökyüzü ışığının gözlemcideki enerji kayması: g^4, g = E_FIDO

    LOOP
    for (int i = 0; i < maxSteps; ++i)
    {
        r = X.x;
        if (isnan(r) || r < rH + 0.01) return float3(0.0, 0.0, 0.0);   // olay ufku

        float3 k1x; float2 k1p;
        KerrDerivatives(X, P, a, b, k1x, k1p);
        if (r > rEscape)
        {
            // Işın geri izleniyor (λ azalıyor): görülen yön -dX/dλ; düz uzayda küresel -> kartezyen.
            float sth = sin(X.y), cth = cos(X.y), sph = sin(X.z), cph = cos(X.z);
            float3 rHat = float3(sth * cph, sth * sph, cth);
            float3 thHat = float3(cth * cph, cth * sph, -sth);
            float3 phHat = float3(-sph, cph, 0.0);
            float3 v = -(k1x.x * rHat + r * k1x.y * thHat + r * sth * k1x.z * phHat);
            float3 dir = normalize(float3(v.x, v.z, -v.y));   // standart (z ekseni = spin) -> sahne (y ekseni = spin)
            return Sky(dir, D(6).z, D(6).x * skyGain, D(5).w > 0.5);
        }

        // RK4, geriye doğru (h < 0). Yakında |h| = ölçek * r; uzakta ivme hızla söndüğünden (r/15)^2 ile büyür,
        // ama r/2'yi aşmaz; olay ufkuna yaklaşırken uzaklıkla orantılı küçülür.
        float h = r * min(0.5, stepScale * max(1.0, (r * r) / 225.0));
        // Kutup ekseni yakınında Boyer-Lindquist koordinat tekilliği: dφ/dλ ∝ 1/sin²θ büyür. GRay'deki adım
        // koşulu (Chan, Psaltis & Özel 2013, §3): bir adımda θ kutba kalan açının, φ ise 1 radyanın en fazla 1/4'ü
        // kadar değişir. Eksenden uzakta bu sınır yukarıdaki adımdan büyük kalır, yani yalnızca eksen yakınında etkilidir.
        float poleDistance = max(abs(sin(X.y)), 1e-4);   // |sin θ|: θ eksenden geçip 0'ın altına / π'nin üstüne inse de geçerli
        h = min(h, 0.25 / (abs(k1x.y) / poleDistance + abs(k1x.z) + 1e-9));
        h = -min(h, max(0.25 * (r - rH), 0.002));
        float3 k2x; float2 k2p; KerrDerivatives(X + 0.5 * h * k1x, P + 0.5 * h * k1p, a, b, k2x, k2p);
        float3 k3x; float2 k3p; KerrDerivatives(X + 0.5 * h * k2x, P + 0.5 * h * k2p, a, b, k3x, k3p);
        float3 k4x; float2 k4p; KerrDerivatives(X + h * k3x, P + h * k3p, a, b, k4x, k4p);
        float3 Xn = X + (h / 6.0) * (k1x + 2.0 * k2x + 2.0 * k3x + k4x);
        float2 Pn = P + (h / 6.0) * (k1p + 2.0 * k2p + 2.0 * k3p + k4p);

        // Ekvator düzlemi (θ = π/2) kesişimi; disk optik olarak kalın kara cisim: ışın orada biter.
        float c0 = cos(X.y), c1 = cos(Xn.y);
        if (showDisk && ((c0 > 0.0) != (c1 > 0.0)))
        {
            float rr = lerp(X.x, Xn.x, c0 / (c0 - c1));
            if (rr >= rin && rr <= rout)
            {
                float T = D(4).z * pow(PageThorneFlux(rr) / D(5).x, 0.25);
                float g = 1.0;
                if (D(5).y > 0.5)
                {
                    float r32 = rr * sqrt(rr);
                    float omegaK = 1.0 / (r32 + a);                                        // dairesel ekvator yörüngesi
                    float ut = (r32 + a) / (pow(rr, 0.75) * sqrt(r32 - 3.0 * sqrt(rr) + 2.0 * a));
                    g = EF / (ut * (1.0 - omegaK * b));
                }
                return XyzToLinearSrgb(BlackbodyXYZ(g * T)) * D(4).w;
            }
        }
        X = Xn;
        P = Pn;
    }
    return float3(0.0, 0.0, 0.0); // adım sınırı: foton yörüngeleri çevresinde dolanan ışın
}
)src";

        const char* HlslPrefix = R"hlsl(
cbuffer BlackHoleData : register(b0) { float4 d[16]; };
#define D(i) d[i]
#define LOOP [loop]
)hlsl";

        const char* HlslSuffix = R"hlsl(
struct VSOutput { float4 Position : SV_POSITION; float2 Ndc : TEXCOORD0; };

VSOutput VSMain(uint id : SV_VertexID)
{
    float2 p = float2((id << 1) & 2, id & 2);
    VSOutput o;
    o.Ndc = p * 2.0 - 1.0;
    o.Position = float4(o.Ndc, 0.0, 1.0);
    return o;
}

float4 PSMain(VSOutput i) : SV_TARGET
{
    return float4(Trace(i.Ndc), 1.0);
}
)hlsl";

        const char* GlslVertex = R"glsl(#version 330 core
out vec2 v_Ndc;
void main()
{
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    v_Ndc = p * 2.0 - 1.0;
    gl_Position = vec4(v_Ndc, 0.0, 1.0);
}
)glsl";

        const char* GlslPrefix = R"glsl(#version 330 core
#define float2 vec2
#define float3 vec3
#define float4 vec4
#define lerp mix
#define frac fract
#define atan2 atan
#define LOOP
#define D(i) u_Data[i]
uniform vec4 u_Data[16];
in vec2 v_Ndc;
out vec4 FragColor;
)glsl";

        const char* GlslSuffix = R"glsl(
void main()
{
    FragColor = vec4(Trace(v_Ndc), 1.0);
}
)glsl";

        // ---- Büyütme: izlenen düşük çözünürlüklü görüntü -> sahne hedefi (doğrusal filtre) ----
        const char* HlslUpscale = R"hlsl(
Texture2D    t0 : register(t0);
SamplerState s0 : register(s0);
struct VSOutput { float4 Position : SV_POSITION; float2 UV : TEXCOORD0; };
VSOutput VSMain(uint id : SV_VertexID)
{
    float2 p = float2((id << 1) & 2, id & 2);
    VSOutput o;
    o.Position = float4(p * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    o.UV = p;
    return o;
}
float4 PSMain(VSOutput i) : SV_TARGET { return float4(t0.SampleLevel(s0, i.UV, 0).rgb, 1.0f); }
)hlsl";

        const char* GlslUpscaleVertex = R"glsl(#version 330 core
out vec2 v_UV;
void main()
{
    vec2 p = vec2(float((gl_VertexID << 1) & 2), float(gl_VertexID & 2));
    v_UV = p;
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
)glsl";

        const char* GlslUpscaleFragment = R"glsl(#version 330 core
in vec2 v_UV;
out vec4 FragColor;
uniform sampler2D u_Tex0;
void main() { FragColor = vec4(texture(u_Tex0, v_UV).rgb, 1.0); }
)glsl";

        // ---- CPU tarafı: normalizasyon sabitleri (shader'daki fonksiyonların aynısı) ----
        double Lobe(double x, double mu, double s1, double s2)
        {
            const double t = (x - mu) / (x < mu ? s1 : s2);
            return std::exp(-0.5 * t * t);
        }

        double BlackbodyY(double T)
        {
            double y = 0.0;
            for (int i = 0; i < 41; ++i)
            {
                const double l = 380.0 + 10.0 * i;
                const double um = l * 0.001;
                const double b = 1.0 / (std::pow(um, 5.0) * (std::exp(14387.77 / (um * std::max(T, 100.0))) - 1.0));
                y += b * (0.821 * Lobe(l, 568.8, 46.9, 40.5) + 0.286 * Lobe(l, 530.9, 16.3, 31.1));
            }
            return y * 10.0;
        }

        struct PageThorneRoots { double a, x0, x1, x2, x3; };

        PageThorneRoots MakeRoots(double spin, double rin)
        {
            const double pi = 3.14159265358979;
            // a = 0'da x2 = 0 olur ve formül 0/0 verir; limit sürekli olduğundan |a| >= 1e-4 ile hesaplanır.
            const double a = std::fabs(spin) < 1e-4 ? (spin < 0 ? -1e-4 : 1e-4) : spin;
            const double t = std::acos(std::clamp(a, -1.0, 1.0));
            return { a, std::sqrt(rin), 2.0 * std::cos((t - pi) / 3.0), 2.0 * std::cos((t + pi) / 3.0), -2.0 * std::cos(t / 3.0) };
        }

        double PageThorneFlux(double r, const PageThorneRoots& k)
        {
            const double a = k.a, x = std::sqrt(r), x0 = k.x0, x1 = k.x1, x2 = k.x2, x3 = k.x3;
            const double bracket = x - x0 - 1.5 * a * std::log(x / x0)
                - 3.0 * (x1 - a) * (x1 - a) / (x1 * (x1 - x2) * (x1 - x3)) * std::log((x - x1) / (x0 - x1))
                - 3.0 * (x2 - a) * (x2 - a) / (x2 * (x2 - x1) * (x2 - x3)) * std::log((x - x2) / (x0 - x2))
                - 3.0 * (x3 - a) * (x3 - a) / (x3 * (x3 - x1) * (x3 - x2)) * std::log((x - x3) / (x0 - x3));
            return std::max(bracket, 0.0) / (x * x * x * x * (x * x * x - 3.0 * x + 2.0 * a));
        }

        void SetVec4(DrawConstants& c, int slot, float x, float y, float z, float w)
        {
            float* p = c.data.data() + slot * 4;
            p[0] = x; p[1] = y; p[2] = z; p[3] = w;
        }

        struct D3 { double x, y, z; };
        double Dot(const D3& a, const float* b) { return a.x * b[0] + a.y * b[1] + a.z * b[2]; }
    }

    float BlackHoleRenderer::HorizonRadius(float spin)
    {
        const double a = std::clamp(static_cast<double>(spin), -0.9999, 0.9999);
        return static_cast<float>(1.0 + std::sqrt(1.0 - a * a));
    }

    float BlackHoleRenderer::IscoRadius(float spin) // Bardeen, Press & Teukolsky 1972, (2.21)
    {
        const double a = std::clamp(static_cast<double>(spin), -0.9999, 0.9999);
        const double z1 = 1.0 + std::cbrt(1.0 - a * a) * (std::cbrt(1.0 + a) + std::cbrt(1.0 - a));
        const double z2 = std::sqrt(3.0 * a * a + z1 * z1);
        const double sign = a >= 0.0 ? 1.0 : -1.0;   // ileri yönlü (prograde) yörünge için eksi
        return static_cast<float>(3.0 + z2 - sign * std::sqrt((3.0 - z1) * (3.0 + z1 + 2.0 * z2)));
    }

    void BlackHoleRenderer::Initialize(Renderer& renderer)
    {
        m_renderer = &renderer;
        ShaderDescription trace;
        trace.usesVertexInput = false;
        trace.debugName = "Kerr Ray Tracer";
        ShaderDescription upscale;
        upscale.usesVertexInput = false;
        upscale.debugName = "Ray Trace Upscale (bilinear)";
        if (renderer.GetBackendType() == BackendType::DirectX11)
        {
            const std::string source = std::string(HlslPrefix) + SharedBody + HlslSuffix;
            trace.language = ShaderLanguage::HLSL;
            trace.vertexSource = source;
            trace.fragmentOrPixelSource = source;
            upscale.language = ShaderLanguage::HLSL;
            upscale.vertexSource = HlslUpscale;
            upscale.fragmentOrPixelSource = HlslUpscale;
        }
        else
        {
            trace.language = ShaderLanguage::GLSL;
            trace.vertexSource = GlslVertex;
            trace.fragmentOrPixelSource = std::string(GlslPrefix) + SharedBody + GlslSuffix;
            upscale.language = ShaderLanguage::GLSL;
            upscale.vertexSource = GlslUpscaleVertex;
            upscale.fragmentOrPixelSource = GlslUpscaleFragment;
        }
        m_traceShader = renderer.CreateShader(trace);
        m_upscaleShader = renderer.CreateShader(upscale);
    }

    void BlackHoleRenderer::Shutdown()
    {
        m_target.reset();
        m_traceShader.reset();
        m_upscaleShader.reset();
        m_renderer = nullptr;
        m_traceWidth = m_traceHeight = 0;
    }

    void BlackHoleRenderer::Trace(const BlackHoleCamera& camera, const BlackHoleSettings& settings,
        uint32_t viewportWidth, uint32_t viewportHeight, float resolutionScale)
    {
        if (!m_traceShader) return;

        const float scale = std::clamp(resolutionScale, 0.1f, 1.0f);
        const uint32_t width = std::max(1u, static_cast<uint32_t>(viewportWidth * scale + 0.5f));
        const uint32_t height = std::max(1u, static_cast<uint32_t>(viewportHeight * scale + 0.5f));
        if (!m_target || width != m_traceWidth || height != m_traceHeight)
        {
            RenderTargetDescription d;
            d.width = width;
            d.height = height;
            d.format = TextureFormat::RGBA16F;
            d.sampleCount = 1;
            d.withDepth = false;
            d.debugName = "Ray Trace Target";
            m_target = m_renderer->CreateRenderTarget(d);
            m_traceWidth = width;
            m_traceHeight = height;
        }

        const double a = std::clamp(static_cast<double>(settings.spin), -0.998, 0.998); // Thorne 1974 sınırı
        const double isco = IscoRadius(static_cast<float>(a));
        const double rin = settings.diskInnerAtIsco ? isco : std::max<double>(settings.diskInner, isco);
        const double rout = std::max<double>(settings.diskOuter, rin + 0.5);
        const PageThorneRoots roots = MakeRoots(a, rin);
        double fluxMax = 1e-30;
        for (int i = 0; i <= 2000; ++i)
        {
            fluxMax = std::max(fluxMax, PageThorneFlux(rin + (rout - rin) * i / 2000.0, roots));
        }
        const double peakY = BlackbodyY(settings.peakTemperatureK);

        // Sahne (y = spin ekseni) -> standart (z = spin ekseni): (x, y, z)_std = (x, -z, y)_sahne
        const double xs = camera.position[0], ys = -camera.position[2], zs = camera.position[1];
        const double R2 = xs * xs + ys * ys + zs * zs;
        const double r = std::sqrt(0.5 * (R2 - a * a + std::sqrt((R2 - a * a) * (R2 - a * a) + 4.0 * a * a * zs * zs)));
        const double theta = std::acos(std::clamp(zs / r, -1.0, 1.0));
        const double phi = std::atan2(ys, xs);
        // ZAMO çerçevesinin r̂, θ̂, φ̂ yönleri (standart), sahne koordinatlarına çevrilmiş: (x, z, -y)
        const double st = std::sin(theta), ct = std::cos(theta), sp = std::sin(phi), cp = std::cos(phi);
        auto toScene = [](double x, double y, double z) { return D3{ x, z, -y }; };
        const D3 rHat = toScene(st * cp, st * sp, ct);
        const D3 thHat = toScene(ct * cp, ct * sp, -st);
        const D3 phHat = toScene(-sp, cp, 0.0);
        auto local = [&](const float* v) { return D3{ Dot(rHat, v), Dot(thHat, v), Dot(phHat, v) }; };
        const D3 f = local(camera.forward), rt = local(camera.right), up = local(camera.up);

        FullscreenPass pass;
        pass.shader = m_traceShader;
        pass.blend = BlendMode::Opaque;
        auto& c = pass.constants;
        SetVec4(c, 0, float(r), float(theta), float(phi), camera.tanHalfFov);
        SetVec4(c, 1, float(f.x), float(f.y), float(f.z), camera.aspect);
        SetVec4(c, 2, float(rt.x), float(rt.y), float(rt.z), settings.stepScale);
        SetVec4(c, 3, float(up.x), float(up.y), float(up.z), static_cast<float>(settings.maxSteps));
        SetVec4(c, 4, float(rin), float(rout), settings.peakTemperatureK, static_cast<float>(settings.diskBrightness / peakY));
        SetVec4(c, 5, static_cast<float>(fluxMax), settings.frequencyShift ? 1.0f : 0.0f, settings.showDisk ? 1.0f : 0.0f,
            settings.checkerSky ? 1.0f : 0.0f);
        SetVec4(c, 6, settings.starBrightness, std::max(500.0f, 4.0f * float(r)), 2.0f * camera.tanHalfFov / float(height), float(a));
        SetVec4(c, 7, float(roots.x0), float(roots.x1), float(roots.x2), float(roots.x3));
        SetVec4(c, 8, float(roots.a), HorizonRadius(float(a)), 0.0f, 0.0f);

        m_renderer->BeginRenderPass(m_target, nullptr, false); // her piksel yazılır; temizleme gerekmez
        m_renderer->DrawFullscreen(pass);
    }

    void BlackHoleRenderer::Composite()
    {
        if (!m_target) return;
        FullscreenPass pass;
        pass.shader = m_upscaleShader;
        pass.inputs[0] = m_target;
        pass.blend = BlendMode::Opaque;
        m_renderer->DrawFullscreen(pass);
    }
}

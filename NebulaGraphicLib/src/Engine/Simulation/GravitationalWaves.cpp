#include "GravitationalWaves.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <vector>

namespace Nebula
{
    namespace
    {
        // Buffer bağlama düzeni (DrawCommand.h): okunan t0..t3 / binding 0..3, yazılan u0..u3 / binding 4..7.
        // Dalga çekirdeği sabitleri: 0 = (N, dx, dt, t)   1 = (m1, m2, a0, küre yarıçapı R)   2 = (a_ISCO, -, -, -)
        // Çizim sabitleri: 0-3 görüş-izdüşüm (column-major)   4 = (kafes düğümü, kafes yarı boyu, N, dx)
        //   5 = (görsel büyütme, t, t_ISCO, renk kazancı)   6 = (m1, m2, a0, a_ISCO)   7 = (viewport w, h, cisim px, parlaklık)
        //   8 = (geçiş: 0 kafes / 1 cisimler, yalnızca yörünge düzlemi, -, -)   9 = (soldurma başı, soldurma sonu, -, -) (görüş derinliği)
        // Buffer A = (h̄xx, h̄yy, h̄zz, h̄xy), B = (h̄xz, h̄yz, 0, 0).

        // Peters 1964 dairesel sarmal yörüngesi, kapalı biçim (ayrıntı başlık dosyasında). Yörünge düzlemi xz (y yukarı).
        // Dönüş değeri: ISCO'ya ulaşılmadıysa true. ISCO'dan sonra konumlar ISCO'da donar.
        const char* HlslBinary = R"hlsl(
static const float Pi = 3.14159265f;

bool Binary(float t, float m1, float m2, float a0, float aIsco, out float3 r1, out float3 r2, out float3 v1, out float3 v2)
{
    const float M = m1 + m2;
    const float mu = m1 * m2 / M;
    const float k = 51.2f * mu * M * M;                       // (256/5) μ M²
    const float aIsco4 = aIsco * aIsco * aIsco * aIsco;
    const float a4 = a0 * a0 * a0 * a0 - k * t;
    const bool active = a4 > aIsco4;
    const float a = sqrt(sqrt(max(a4, aIsco4)));
    const float phi = 1.6f * sqrt(M) / k * (a0 * a0 * sqrt(a0) - a * a * sqrt(a)); // 8√M/(5k) (a0^2.5 - a^2.5)
    const float w = sqrt(M / (a * a * a));                    // Kepler
    const float adot = active ? -0.25f * k / (a * a * a) : 0.0f; // da/dt = -(64/5) μ M² / a³
    float s, c;
    sincos(phi, s, c);
    const float3 e = float3(c, 0.0f, s);
    const float3 ephi = float3(-s, 0.0f, c);
    const float3 vrel = adot * e + a * w * ephi;
    r1 = (m2 / M) * a * e;
    r2 = -(m1 / M) * a * e;
    v1 = (m2 / M) * vrel;
    v2 = -(m1 / M) * vrel;
    return active;
}
)hlsl";

        const char* GlslBinary = R"glsl(
const float Pi = 3.14159265;

bool Binary(float t, float m1, float m2, float a0, float aIsco, out vec3 r1, out vec3 r2, out vec3 v1, out vec3 v2)
{
    float M = m1 + m2;
    float mu = m1 * m2 / M;
    float k = 51.2 * mu * M * M;
    float aIsco4 = aIsco * aIsco * aIsco * aIsco;
    float a4 = a0 * a0 * a0 * a0 - k * t;
    bool inspiralling = a4 > aIsco4;
    float a = sqrt(sqrt(max(a4, aIsco4)));
    float phi = 1.6 * sqrt(M) / k * (a0 * a0 * sqrt(a0) - a * a * sqrt(a));
    float w = sqrt(M / (a * a * a));
    float adot = inspiralling ? -0.25 * k / (a * a * a) : 0.0;
    vec3 e = vec3(cos(phi), 0.0, sin(phi));
    vec3 ephi = vec3(-sin(phi), 0.0, cos(phi));
    vec3 vrel = adot * e + a * w * ephi;
    r1 = (m2 / M) * a * e;
    r2 = -(m1 / M) * a * e;
    v1 = (m2 / M) * vrel;
    v2 = -(m1 / M) * vrel;
    return inspiralling;
}
)glsl";

        // Dalga denklemi: iç hücrelerde leapfrog + 7 noktalı Laplace, sınırda Sommerfeld. Kaynak her hücrede ikilinin
        // o andaki durumundan analitik olarak hesaplanır (n = 1 politrop küreleri + Landau-Lifshitz Newton gerilmesi).
        const char* HlslWave = R"hlsl(
cbuffer SimData : register(b0) { float4 d[16]; };
StructuredBuffer<float4>   HA : register(t0);   // seviye n
StructuredBuffer<float4>   HB : register(t1);
RWStructuredBuffer<float4> OA : register(u0);   // giriş: seviye n-1, çıkış: seviye n+1
RWStructuredBuffer<float4> OB : register(u1);

// Bir n = 1 politrop küresinin katkısı: ρ v v + p δ (madde) ve ∇Φ (alan gerilmesi için toplanır).
void Body(float3 x, float3 r, float3 v, float m, float R, inout float4 SA, inout float4 SB, inout float3 g)
{
    const float3 dd = x - r;
    const float rr = length(dd);
    float rho = 0.0f, dphi;
    if (rr < R)
    {
        const float xi = Pi * rr / R;
        rho = Pi * m / (4.0f * R * R * R) * (xi > 1e-4f ? sin(xi) / xi : 1.0f);
        // dΦ/dr = (π m / R²)(sin ξ - ξ cos ξ) / ξ²; küçük ξ için seri ξ/3 - ξ³/30
        dphi = Pi * m / (R * R) * (xi > 0.05f ? (sin(xi) - xi * cos(xi)) / (xi * xi) : xi / 3.0f - xi * xi * xi / 30.0f);
    }
    else
    {
        dphi = m / (rr * rr);
    }
    const float p = 2.0f * R * R / Pi * rho * rho;                       // hidrostatik denge: p = K ρ², K = 2R²/π
    SA += float4(rho * v.x * v.x + p, rho * v.y * v.y + p, rho * v.z * v.z + p, rho * v.x * v.y);
    SB += float4(rho * v.x * v.z, rho * v.y * v.z, 0.0f, 0.0f);
    g += dphi * dd / max(rr, 1e-6f);                                     // ∇Φ
}

// 16π T_ij
void Source(float3 x, float t, out float4 SA, out float4 SB)
{
    SA = float4(0, 0, 0, 0);
    SB = float4(0, 0, 0, 0);
    float3 r1, r2, v1, v2;
    if (!Binary(t, d[1].x, d[1].y, d[1].z, d[2].x, r1, r2, v1, v2)) return; // ISCO sonrası: kaynak modellenmez
    float3 g = float3(0, 0, 0);
    Body(x, r1, v1, d[1].x, d[1].w, SA, SB, g);
    Body(x, r2, v2, d[1].y, d[1].w, SA, SB, g);
    // Newton alanının gerilmesi (Landau & Lifshitz §96): (1/4π)(∂iΦ ∂jΦ - ½ δij |∇Φ|²)
    const float g2 = dot(g, g);
    SA += (float4(g.x * g.x, g.y * g.y, g.z * g.z, g.x * g.y) - float4(0.5f * g2, 0.5f * g2, 0.5f * g2, 0.0f)) / (4.0f * Pi);
    SB += float4(g.x * g.z, g.y * g.z, 0.0f, 0.0f) / (4.0f * Pi);
    SA *= 16.0f * Pi;
    SB *= 16.0f * Pi;
}

// Sommerfeld sınırında bir eksen boyunca türev: yüzde rüzgâr yönlü tek taraflı (giden dalga), içeride merkezi.
void AxisDerivative(uint idx, uint ic, uint stride, uint N, float dx, out float4 dA, out float4 dB)
{
    if (ic == 0)          { dA = (HA[idx + stride] - HA[idx]) / dx;  dB = (HB[idx + stride] - HB[idx]) / dx; }
    else if (ic == N - 1) { dA = (HA[idx] - HA[idx - stride]) / dx;  dB = (HB[idx] - HB[idx - stride]) / dx; }
    else                  { dA = (HA[idx + stride] - HA[idx - stride]) / (2.0f * dx); dB = (HB[idx + stride] - HB[idx - stride]) / (2.0f * dx); }
}

[numthreads(256, 1, 1)]
void CSMain(uint3 tid : SV_DispatchThreadID)
{
    const uint N = (uint)(d[0].x + 0.5f);
    const uint idx = tid.x;
    if (idx >= N * N * N) return;
    const uint i = idx % N, j = (idx / N) % N, k = idx / (N * N);
    const float dx = d[0].y, dt = d[0].z, t = d[0].w;
    const float3 x = (float3(i, j, k) + 0.5f - 0.5f * (float)N) * dx;
    const float4 a = HA[idx];
    const float4 b = HB[idx];
    float4 na, nb;
    if (i > 0 && j > 0 && k > 0 && i < N - 1 && j < N - 1 && k < N - 1)
    {
        const uint sy = N, sz = N * N;
        const float4 lapA = (HA[idx - 1] + HA[idx + 1] + HA[idx - sy] + HA[idx + sy] + HA[idx - sz] + HA[idx + sz] - 6.0f * a) / (dx * dx);
        const float4 lapB = (HB[idx - 1] + HB[idx + 1] + HB[idx - sy] + HB[idx + sy] + HB[idx - sz] + HB[idx + sz] - 6.0f * b) / (dx * dx);
        float4 SA, SB;
        Source(x, t, SA, SB);
        na = 2.0f * a - OA[idx] + dt * dt * (lapA + SA);   // ∂²t h̄ = ∇² h̄ + 16π T
        nb = 2.0f * b - OB[idx] + dt * dt * (lapB + SB);
    }
    else
    {
        // Sommerfeld: ∂t f = -(x^i / r) ∂i f - f / r  (f ~ u(t - r) / r giden dalga)
        const float r = length(x);
        float4 dxA, dxB, dyA, dyB, dzA, dzB;
        AxisDerivative(idx, i, 1, N, dx, dxA, dxB);
        AxisDerivative(idx, j, N, N, dx, dyA, dyB);
        AxisDerivative(idx, k, N * N, N, dx, dzA, dzB);
        na = a - dt * ((x.x * dxA + x.y * dyA + x.z * dzA) / r + a / r);
        nb = b - dt * ((x.x * dxB + x.y * dyB + x.z * dzB) / r + b / r);
    }
    OA[idx] = na;
    OB[idx] = nb;
}
)hlsl";

        const char* GlslWave = R"glsl(
layout(local_size_x = 256) in;
layout(std430, binding = 0) readonly buffer HABuf { vec4 HA[]; };
layout(std430, binding = 1) readonly buffer HBBuf { vec4 HB[]; };
layout(std430, binding = 4)          buffer OABuf { vec4 OA[]; };
layout(std430, binding = 5)          buffer OBBuf { vec4 OB[]; };
uniform vec4 u_Data[16];

void Body(vec3 x, vec3 r, vec3 v, float m, float R, inout vec4 SA, inout vec4 SB, inout vec3 g)
{
    vec3 dd = x - r;
    float rr = length(dd);
    float rho = 0.0, dphi;
    if (rr < R)
    {
        float xi = Pi * rr / R;
        rho = Pi * m / (4.0 * R * R * R) * (xi > 1e-4 ? sin(xi) / xi : 1.0);
        dphi = Pi * m / (R * R) * (xi > 0.05 ? (sin(xi) - xi * cos(xi)) / (xi * xi) : xi / 3.0 - xi * xi * xi / 30.0);
    }
    else
    {
        dphi = m / (rr * rr);
    }
    float p = 2.0 * R * R / Pi * rho * rho;
    SA += vec4(rho * v.x * v.x + p, rho * v.y * v.y + p, rho * v.z * v.z + p, rho * v.x * v.y);
    SB += vec4(rho * v.x * v.z, rho * v.y * v.z, 0.0, 0.0);
    g += dphi * dd / max(rr, 1e-6);
}

void Source(vec3 x, float t, out vec4 SA, out vec4 SB)
{
    SA = vec4(0.0);
    SB = vec4(0.0);
    vec3 r1, r2, v1, v2;
    if (!Binary(t, u_Data[1].x, u_Data[1].y, u_Data[1].z, u_Data[2].x, r1, r2, v1, v2)) return;
    vec3 g = vec3(0.0);
    Body(x, r1, v1, u_Data[1].x, u_Data[1].w, SA, SB, g);
    Body(x, r2, v2, u_Data[1].y, u_Data[1].w, SA, SB, g);
    float g2 = dot(g, g);
    SA += (vec4(g.x * g.x, g.y * g.y, g.z * g.z, g.x * g.y) - vec4(0.5 * g2, 0.5 * g2, 0.5 * g2, 0.0)) / (4.0 * Pi);
    SB += vec4(g.x * g.z, g.y * g.z, 0.0, 0.0) / (4.0 * Pi);
    SA *= 16.0 * Pi;
    SB *= 16.0 * Pi;
}

void AxisDerivative(uint idx, uint ic, uint stride, uint N, float dx, out vec4 dA, out vec4 dB)
{
    if (ic == 0u)           { dA = (HA[idx + stride] - HA[idx]) / dx;  dB = (HB[idx + stride] - HB[idx]) / dx; }
    else if (ic == N - 1u)  { dA = (HA[idx] - HA[idx - stride]) / dx;  dB = (HB[idx] - HB[idx - stride]) / dx; }
    else                    { dA = (HA[idx + stride] - HA[idx - stride]) / (2.0 * dx); dB = (HB[idx + stride] - HB[idx - stride]) / (2.0 * dx); }
}

void main()
{
    uint N = uint(u_Data[0].x + 0.5);
    uint idx = gl_GlobalInvocationID.x;
    if (idx >= N * N * N) return;
    uint i = idx % N, j = (idx / N) % N, k = idx / (N * N);
    float dx = u_Data[0].y, dt = u_Data[0].z, t = u_Data[0].w;
    vec3 x = (vec3(i, j, k) + 0.5 - 0.5 * float(N)) * dx;
    vec4 a = HA[idx];
    vec4 b = HB[idx];
    vec4 na, nb;
    if (i > 0u && j > 0u && k > 0u && i < N - 1u && j < N - 1u && k < N - 1u)
    {
        uint sy = N, sz = N * N;
        vec4 lapA = (HA[idx - 1u] + HA[idx + 1u] + HA[idx - sy] + HA[idx + sy] + HA[idx - sz] + HA[idx + sz] - 6.0 * a) / (dx * dx);
        vec4 lapB = (HB[idx - 1u] + HB[idx + 1u] + HB[idx - sy] + HB[idx + sy] + HB[idx - sz] + HB[idx + sz] - 6.0 * b) / (dx * dx);
        vec4 SA, SB;
        Source(x, t, SA, SB);
        na = 2.0 * a - OA[idx] + dt * dt * (lapA + SA);
        nb = 2.0 * b - OB[idx] + dt * dt * (lapB + SB);
    }
    else
    {
        float r = length(x);
        vec4 dxA, dxB, dyA, dyB, dzA, dzB;
        AxisDerivative(idx, i, 1u, N, dx, dxA, dxB);
        AxisDerivative(idx, j, N, N, dx, dyA, dyB);
        AxisDerivative(idx, k, N * N, N, dx, dzA, dzB);
        na = a - dt * ((x.x * dxA + x.y * dyA + x.z * dzA) / r + a / r);
        nb = b - dt * ((x.x * dxB + x.y * dyB + x.z * dzB) / r + b / r);
    }
    OA[idx] = na;
    OB[idx] = nb;
}
)glsl";

        // ---------------- Kafes ----------------
        // Düğüm (i, j, k), referans konum X = -H + (i, j, k) L, indeks i + n (j + n k). n tek sayıdır (y = 0 katmanı var).
        // Düğüm gerilmesi sabitleri: 0 = (N, dx, n, H)
        // Gevşetme sabitleri:        0 = (n, L, A, κ)
        // Çizim sabitleri: 0-3 görüş-izdüşüm   4 = (n, H, L, A)   5 = (t, t_ISCO, renk kazancı, parlaklık)
        //   6 = (m1, m2, a0, a_ISCO)   7 = (viewport w, h, cisim px, çizgi px)   8 = (geçiş, yalnızca düzlem, yaprak bölünmesi, -)
        //   9 = (derinlik soldurma başı, sonu)     geçiş: 0 kenar çizgileri, 1 cisimler, 2 piksel shader yaprakları

        const char* HlslLatticeCommon = R"hlsl(
float3x3 Sym(float4 a, float4 b)
{
    return float3x3(a.x, a.w, b.x,
                    a.w, a.y, b.y,
                    b.x, b.y, a.z);
}

// Λ_ij,kl h_kl = (P h P)_ij - ½ P_ij tr(P h),  P = I - n̂n̂  (Maggiore 2008, denklem 1.39)
float3x3 TransverseTraceless(float3x3 h, float3 n)
{
    const float3x3 P = float3x3(1, 0, 0, 0, 1, 0, 0, 0, 1) - float3x3(n.x * n, n.y * n, n.z * n);
    const float3x3 PhP = mul(P, mul(h, P));
    const float tr = PhP[0][0] + PhP[1][1] + PhP[2][2];
    return PhP - 0.5f * tr * P;
}
)hlsl";

        // Her düğümde h̄ ızgaradan üç doğrusal örneklenir ve radyal n̂ ile TT izdüşümü alınır.
        const char* HlslNodeStrain = R"hlsl(
cbuffer SimData : register(b0) { float4 d[16]; };
StructuredBuffer<float4>   HA : register(t0);
StructuredBuffer<float4>   HB : register(t1);
RWStructuredBuffer<float4> NA : register(u0);
RWStructuredBuffer<float4> NB : register(u1);

[numthreads(64, 1, 1)]
void CSMain(uint3 tid : SV_DispatchThreadID)
{
    const uint nl = (uint)(d[0].z + 0.5f);
    const uint idx = tid.x;
    if (idx >= nl * nl * nl) return;
    const float H = d[0].w;
    const float L = 2.0f * H / (float)(nl - 1);
    const float3 X = -H + float3(idx % nl, (idx / nl) % nl, idx / (nl * nl)) * L;

    const float N = d[0].x, dx = d[0].y;
    const uint n = (uint)(N + 0.5f);
    const float3 g = clamp(X / dx + 0.5f * N - 0.5f, 0.0f, N - 1.001f);
    const uint3 i0 = (uint3)floor(g);
    const float3 f = g - (float3)i0;
    float4 A = float4(0, 0, 0, 0), B = float4(0, 0, 0, 0);
    [unroll] for (uint c = 0; c < 8; ++c)
    {
        const uint3 o = uint3(c & 1u, (c >> 1) & 1u, (c >> 2) & 1u);
        const float w = (o.x != 0 ? f.x : 1.0f - f.x) * (o.y != 0 ? f.y : 1.0f - f.y) * (o.z != 0 ? f.z : 1.0f - f.z);
        const uint gi = (i0.x + o.x) + n * ((i0.y + o.y) + n * (i0.z + o.z));
        A += w * HA[gi];
        B += w * HB[gi];
    }
    const float r = length(X);
    float3x3 h = (float3x3)0;
    if (r > 1e-3f) h = TransverseTraceless(Sym(A, B), X / r);
    NA[idx] = float4(h[0][0], h[1][1], h[2][2], h[0][1]);
    NB[idx] = float4(h[0][2], h[1][2], 0.0f, 0.0f);
}
)hlsl";

        // Doğrusal elastik gömme, Jacobi yinelemesi. Düğüm a için en küçük kareler normal denklemi:
        //   (Σ ê êᵀ + κ I) u_a = Σ ê (ê·u_b - δ_ab),   δ_ab = |ab| · ½ A ê·h_ab·ê,  h_ab = ½(h_a + h_b)
        // Komşular: 6 eksen + 12 yüz köşegeni (yalnızca eksen kenarlarıyla ağ makaslamaya karşı rijit olmaz).
        const char* HlslRelax = R"hlsl(
cbuffer SimData : register(b0) { float4 d[16]; };
StructuredBuffer<float4>   U  : register(t0);
StructuredBuffer<float4>   NA : register(t1);
StructuredBuffer<float4>   NB : register(t2);
RWStructuredBuffer<float4> UO : register(u0);

static const int3 Offsets[18] = {
    int3(1, 0, 0), int3(-1, 0, 0), int3(0, 1, 0), int3(0, -1, 0), int3(0, 0, 1), int3(0, 0, -1),
    int3(1, 1, 0), int3(1, -1, 0), int3(-1, 1, 0), int3(-1, -1, 0),
    int3(1, 0, 1), int3(1, 0, -1), int3(-1, 0, 1), int3(-1, 0, -1),
    int3(0, 1, 1), int3(0, 1, -1), int3(0, -1, 1), int3(0, -1, -1) };

[numthreads(64, 1, 1)]
void CSMain(uint3 tid : SV_DispatchThreadID)
{
    const int n = (int)(d[0].x + 0.5f);
    const uint idx = tid.x;
    if (idx >= (uint)(n * n * n)) return;
    const int3 c = int3(idx % n, (idx / n) % n, idx / (n * n));
    const float L = d[0].y, A = d[0].z, kappa = d[0].w;
    const float3x3 ha = Sym(NA[idx], NB[idx]);
    float3x3 K = kappa * float3x3(1, 0, 0, 0, 1, 0, 0, 0, 1);
    float3 rhs = float3(0, 0, 0);
    [loop] for (uint q = 0; q < 18; ++q)
    {
        const int3 cb = c + Offsets[q];
        if (any(cb < 0) || any(cb >= n)) continue;
        const uint b = cb.x + n * (cb.y + n * cb.z);
        const float3 o = (float3)Offsets[q];
        const float lo = length(o);
        const float3 e = o / lo;
        const float3x3 hm = 0.5f * (ha + Sym(NA[b], NB[b]));
        const float delta = lo * L * 0.5f * A * dot(e, mul(hm, e));   // kenarın hedef uzama miktarı
        K += float3x3(e.x * e, e.y * e, e.z * e);
        rhs += e * (dot(e, U[b].xyz) - delta);
    }
    // Simetrik 3x3 çözüm: K⁻¹ = [c0 c1 c2] / det, c_i satır çapraz çarpımları
    const float3 c0 = cross(K[1], K[2]), c1 = cross(K[2], K[0]), c2 = cross(K[0], K[1]);
    const float det = dot(K[0], c0);
    UO[idx] = float4((c0 * rhs.x + c1 * rhs.y + c2 * rhs.z) / det, 0.0f);
}
)hlsl";

        const char* HlslDraw = R"hlsl(
cbuffer DrawData : register(b0) { float4 d[16]; };
StructuredBuffer<float4> U  : register(t0);
StructuredBuffer<float4> NA : register(t1);
StructuredBuffer<float4> NB : register(t2);

struct VSOutput
{
    float4 Position : SV_POSITION;
    float3 Color : COLOR0;
    float2 Corner : TEXCOORD0;
    float  Mode : TEXCOORD1;
    float3 Ref : TEXCOORD2;
    float  Fade : TEXCOORD3;
    float  Family : TEXCOORD4;
};

static const float2 Corners[6] = { float2(-1, -1), float2(1, -1), float2(1, 1), float2(-1, -1), float2(1, 1), float2(-1, 1) };

uint NodeCount() { return (uint)(d[4].x + 0.5f); }
float3 NodeRef(uint3 c) { return -d[4].y + (float3)c * d[4].z; }
uint NodeIndex(uint3 c) { const uint n = NodeCount(); return c.x + n * (c.y + n * c.z); }

// Düğüm verisinin (yer değiştirme ve h^TT) referans konumda üç doğrusal ara değeri: yer değiştirme alanı süreklidir.
void NodeInterp(float3 X, out float3 u, out float3x3 h)
{
    const uint n = NodeCount();
    const float3 g = clamp((X + d[4].y) / d[4].z, 0.0f, (float)n - 1.001f);
    const uint3 i0 = (uint3)floor(g);
    const float3 f = g - (float3)i0;
    u = float3(0, 0, 0);
    float4 A = float4(0, 0, 0, 0), B = float4(0, 0, 0, 0);
    [unroll] for (uint c = 0; c < 8; ++c)
    {
        const uint3 o = uint3(c & 1u, (c >> 1) & 1u, (c >> 2) & 1u);
        const float w = (o.x != 0 ? f.x : 1.0f - f.x) * (o.y != 0 ? f.y : 1.0f - f.y) * (o.z != 0 ? f.z : 1.0f - f.z);
        const uint i = NodeIndex(i0 + o);
        u += w * U[i].xyz;
        A += w * NA[i];
        B += w * NB[i];
    }
    h = Sym(A, B);
}

// δL/L = ½ ê·h^TT·ê (gerçek, büyütülmemiş). Renk büyütülmüş gerilmeyle doyar. ISCO sonrası etkilenen bölge soluk.
float3 StrainColor(float strain, float r)
{
    const float s = strain * d[4].w * d[5].z;
    float3 c = float3(0.06f, 0.08f, 0.12f) + (s > 0.0f ? float3(1.0f, 0.30f, 0.10f) : float3(0.10f, 0.40f, 1.0f)) * min(abs(s), 3.0f);
    if (d[5].x > d[5].y && r < d[5].x - d[5].y) c = float3(0.07f, 0.07f, 0.07f);
    return c * d[5].w;
}

float DepthFade(float w)
{
    return d[9].y > d[9].x ? lerp(1.0f, 0.25f, saturate((w - d[9].x) / (d[9].y - d[9].x))) : 1.0f;
}

VSOutput VSMain(uint id : SV_VertexID)
{
    VSOutput o;
    o.Color = float3(0, 0, 0);
    o.Corner = float2(0, 0);
    o.Mode = d[8].x;
    o.Ref = float3(0, 0, 0);
    o.Family = 0.0f;
    const uint n = NodeCount();
    float3 pos;
    if (d[8].x < 0.5f)
    {
        // Kenar çizgileri: iki uç da düğümlerin yer değiştirmiş konumudur; komşu kenarlar düğümü paylaşır.
        const uint edge = id / 2;
        const bool far = (id & 1u) != 0;
        uint3 ca;
        uint axis;
        if (d[8].y > 0.5f)
        {
            const uint per = n * (n - 1);
            const uint plane = edge / per, r = edge % per;
            const uint along = r % (n - 1), u = r / (n - 1);
            axis = plane == 0 ? 0u : 2u;
            ca = plane == 0 ? uint3(along, n / 2, u) : uint3(u, n / 2, along);
        }
        else
        {
            const uint per = n * n * (n - 1);
            axis = edge / per;
            const uint r = edge % per;
            const uint along = r % (n - 1), u = (r / (n - 1)) % n, w = r / ((n - 1) * n);
            ca = axis == 0 ? uint3(along, u, w) : (axis == 1 ? uint3(u, along, w) : uint3(u, w, along));
        }
        const uint3 step = axis == 0 ? uint3(1, 0, 0) : (axis == 1 ? uint3(0, 1, 0) : uint3(0, 0, 1));
        const uint3 cb = ca + step;
        const uint ia = NodeIndex(ca), ib = NodeIndex(cb);
        pos = far ? NodeRef(cb) + U[ib].xyz : NodeRef(ca) + U[ia].xyz;
        const float3 e = (float3)step;
        const float3x3 h = 0.5f * (Sym(NA[ia], NB[ia]) + Sym(NA[ib], NB[ib]));
        o.Color = StrainColor(0.5f * dot(e, mul(h, e)), length(0.5f * (NodeRef(ca) + NodeRef(cb))));
    }
    else if (d[8].x < 1.5f)
    {
        float3 r1, r2, v1, v2;
        const bool active = Binary(d[5].x, d[6].x, d[6].y, d[6].z, d[6].w, r1, r2, v1, v2);
        pos = (id / 6) == 0 ? r1 : r2;
        o.Corner = Corners[id % 6];
        o.Color = active ? float3(0.9f, 0.9f, 1.0f) : float3(0.35f, 0.35f, 0.4f);
    }
    else
    {
        // Piksel shader yaprakları: aile 0 = y sabit katmanlar (x ve z çizgileri), aile 1 = x sabit katmanlar (y çizgileri).
        const uint T = (uint)(d[8].z + 0.5f);
        const uint Q = (n - 1) * T;
        const uint perSheet = Q * Q * 6;
        const uint sheet = id / perSheet, rem = id % perSheet, quad = rem / 6;
        const float2 st = (float2(quad % Q, quad / Q) + (Corners[rem % 6] * 0.5f + 0.5f)) / (float)Q;
        const float H = d[4].y;
        uint family, layer;
        if (d[8].y > 0.5f) { family = 0; layer = n / 2; }
        else { family = sheet / n; layer = sheet % n; }
        const float lc = -H + (float)layer * d[4].z;
        const float a = -H + st.x * 2.0f * H, b = -H + st.y * 2.0f * H;
        const float3 X = family == 0 ? float3(a, lc, b) : float3(lc, a, b);
        float3 u;
        float3x3 h;
        NodeInterp(X, u, h);
        pos = X + u;
        o.Ref = X;
        o.Family = (float)family;
    }
    float4 clip = mul(float4(pos, 1.0f), float4x4(d[0], d[1], d[2], d[3]));
    o.Fade = DepthFade(clip.w);
    if (d[8].x < 0.5f) o.Color *= o.Fade;
    clip.xy += o.Corner * d[7].z * 2.0f / d[7].xy * clip.w;
    clip.z = clip.z * 0.5f + clip.w * 0.5f;   // GL [-1,1] -> D3D [0,1]
    o.Position = clip;
    return o;
}

// Ekran-uzayı türeviyle (fwidth) piksel cinsinden uzaklık: sabit kalınlıkta, kenarı yumuşatılmış çizgi.
float LineCoverage(float g, float fw)
{
    const float dist = abs(frac(g + 0.5f) - 0.5f) / max(fw, 1e-6f);
    return saturate(0.5f * d[7].w + 0.5f - dist);
}

float4 PSMain(VSOutput i) : SV_TARGET
{
    if (i.Mode > 0.5f && i.Mode < 1.5f)
    {
        if (dot(i.Corner, i.Corner) > 1.0f) discard;
        return float4(i.Color, 1.0f);
    }
    if (i.Mode < 0.5f) return float4(i.Color, 1.0f);

    const float3 g = (i.Ref + d[4].y) / d[4].z;   // referans kafes koordinatı: düğümler tamsayı
    const float3 fw = fwidth(g);
    float cov1, cov2;
    float3 e1, e2;
    if (i.Family < 0.5f) { cov1 = LineCoverage(g.z, fw.z); e1 = float3(1, 0, 0); cov2 = LineCoverage(g.x, fw.x); e2 = float3(0, 0, 1); }
    else                 { cov1 = LineCoverage(g.z, fw.z); e1 = float3(0, 1, 0); cov2 = 0.0f; e2 = e1; }
    const float alpha = max(cov1, cov2);
    if (alpha < 0.01f) discard;
    float3 u;
    float3x3 h;
    NodeInterp(i.Ref, u, h);                      // piksel başına gerilme
    const float3 e = cov1 >= cov2 ? e1 : e2;
    const float3 color = StrainColor(0.5f * dot(e, mul(h, e)), length(i.Ref)) * i.Fade;
    return float4(color, alpha);
}
)hlsl";

        const char* GlslLatticeCommon = R"glsl(
mat3 Sym(vec4 a, vec4 b)
{
    return mat3(a.x, a.w, b.x,
                a.w, a.y, b.y,
                b.x, b.y, a.z);   // simetrik: sütun/satır düzeni fark etmez
}

mat3 TransverseTraceless(mat3 h, vec3 n)
{
    mat3 P = mat3(1.0) - outerProduct(n, n);
    mat3 PhP = P * h * P;
    float tr = PhP[0][0] + PhP[1][1] + PhP[2][2];
    return PhP - 0.5 * tr * P;
}
)glsl";

        const char* GlslNodeStrain = R"glsl(
layout(local_size_x = 64) in;
layout(std430, binding = 0) readonly buffer HABuf { vec4 HA[]; };
layout(std430, binding = 1) readonly buffer HBBuf { vec4 HB[]; };
layout(std430, binding = 4) writeonly buffer NABuf { vec4 NA[]; };
layout(std430, binding = 5) writeonly buffer NBBuf { vec4 NB[]; };
uniform vec4 u_Data[16];

void main()
{
    uint nl = uint(u_Data[0].z + 0.5);
    uint idx = gl_GlobalInvocationID.x;
    if (idx >= nl * nl * nl) return;
    float H = u_Data[0].w;
    float L = 2.0 * H / float(nl - 1u);
    vec3 X = -H + vec3(idx % nl, (idx / nl) % nl, idx / (nl * nl)) * L;

    float N = u_Data[0].x, dx = u_Data[0].y;
    uint n = uint(N + 0.5);
    vec3 g = clamp(X / dx + 0.5 * N - 0.5, 0.0, N - 1.001);
    uvec3 i0 = uvec3(floor(g));
    vec3 f = g - vec3(i0);
    vec4 A = vec4(0.0), B = vec4(0.0);
    for (uint c = 0u; c < 8u; ++c)
    {
        uvec3 o = uvec3(c & 1u, (c >> 1) & 1u, (c >> 2) & 1u);
        float w = (o.x == 1u ? f.x : 1.0 - f.x) * (o.y == 1u ? f.y : 1.0 - f.y) * (o.z == 1u ? f.z : 1.0 - f.z);
        uint gi = (i0.x + o.x) + n * ((i0.y + o.y) + n * (i0.z + o.z));
        A += w * HA[gi];
        B += w * HB[gi];
    }
    float r = length(X);
    mat3 h = mat3(0.0);
    if (r > 1e-3) h = TransverseTraceless(Sym(A, B), X / r);
    NA[idx] = vec4(h[0][0], h[1][1], h[2][2], h[0][1]);
    NB[idx] = vec4(h[0][2], h[1][2], 0.0, 0.0);
}
)glsl";

        const char* GlslRelax = R"glsl(
layout(local_size_x = 64) in;
layout(std430, binding = 0) readonly buffer UBuf  { vec4 U[]; };
layout(std430, binding = 1) readonly buffer NABuf { vec4 NA[]; };
layout(std430, binding = 2) readonly buffer NBBuf { vec4 NB[]; };
layout(std430, binding = 4) writeonly buffer UOBuf { vec4 UO[]; };
uniform vec4 u_Data[16];

const ivec3 Offsets[18] = ivec3[18](
    ivec3(1, 0, 0), ivec3(-1, 0, 0), ivec3(0, 1, 0), ivec3(0, -1, 0), ivec3(0, 0, 1), ivec3(0, 0, -1),
    ivec3(1, 1, 0), ivec3(1, -1, 0), ivec3(-1, 1, 0), ivec3(-1, -1, 0),
    ivec3(1, 0, 1), ivec3(1, 0, -1), ivec3(-1, 0, 1), ivec3(-1, 0, -1),
    ivec3(0, 1, 1), ivec3(0, 1, -1), ivec3(0, -1, 1), ivec3(0, -1, -1));

void main()
{
    int n = int(u_Data[0].x + 0.5);
    uint idx = gl_GlobalInvocationID.x;
    if (idx >= uint(n * n * n)) return;
    ivec3 c = ivec3(int(idx) % n, (int(idx) / n) % n, int(idx) / (n * n));
    float L = u_Data[0].y, A = u_Data[0].z, kappa = u_Data[0].w;
    mat3 ha = Sym(NA[idx], NB[idx]);
    mat3 K = kappa * mat3(1.0);
    vec3 rhs = vec3(0.0);
    for (int q = 0; q < 18; ++q)
    {
        ivec3 cb = c + Offsets[q];
        if (any(lessThan(cb, ivec3(0))) || any(greaterThanEqual(cb, ivec3(n)))) continue;
        uint b = uint(cb.x + n * (cb.y + n * cb.z));
        vec3 o = vec3(Offsets[q]);
        float lo = length(o);
        vec3 e = o / lo;
        mat3 hm = 0.5 * (ha + Sym(NA[b], NB[b]));
        float delta = lo * L * 0.5 * A * dot(e, hm * e);
        K += outerProduct(e, e);
        rhs += e * (dot(e, U[b].xyz) - delta);
    }
    // K simetrik: sütunlar = satırlar
    vec3 k0 = K[0], k1 = K[1], k2 = K[2];
    vec3 c0 = cross(k1, k2), c1 = cross(k2, k0), c2 = cross(k0, k1);
    float det = dot(k0, c0);
    UO[idx] = vec4((c0 * rhs.x + c1 * rhs.y + c2 * rhs.z) / det, 0.0);
}
)glsl";

        // GLSL çizim: ortak kısım hem vertex hem fragment shader'a eklenir.
        const char* GlslDrawCommon = R"glsl(
layout(std430, binding = 0) readonly buffer UBuf  { vec4 U[]; };
layout(std430, binding = 1) readonly buffer NABuf { vec4 NA[]; };
layout(std430, binding = 2) readonly buffer NBBuf { vec4 NB[]; };
uniform vec4 u_Data[16];

uint NodeCount() { return uint(u_Data[4].x + 0.5); }
vec3 NodeRef(uvec3 c) { return -u_Data[4].y + vec3(c) * u_Data[4].z; }
uint NodeIndex(uvec3 c) { uint n = NodeCount(); return c.x + n * (c.y + n * c.z); }

void NodeInterp(vec3 X, out vec3 u, out mat3 h)
{
    uint n = NodeCount();
    vec3 g = clamp((X + u_Data[4].y) / u_Data[4].z, 0.0, float(n) - 1.001);
    uvec3 i0 = uvec3(floor(g));
    vec3 f = g - vec3(i0);
    u = vec3(0.0);
    vec4 A = vec4(0.0), B = vec4(0.0);
    for (uint c = 0u; c < 8u; ++c)
    {
        uvec3 o = uvec3(c & 1u, (c >> 1) & 1u, (c >> 2) & 1u);
        float w = (o.x == 1u ? f.x : 1.0 - f.x) * (o.y == 1u ? f.y : 1.0 - f.y) * (o.z == 1u ? f.z : 1.0 - f.z);
        uint i = NodeIndex(i0 + o);
        u += w * U[i].xyz;
        A += w * NA[i];
        B += w * NB[i];
    }
    h = Sym(A, B);
}

vec3 StrainColor(float strain, float r)
{
    float s = strain * u_Data[4].w * u_Data[5].z;
    vec3 c = vec3(0.06, 0.08, 0.12) + (s > 0.0 ? vec3(1.0, 0.30, 0.10) : vec3(0.10, 0.40, 1.0)) * min(abs(s), 3.0);
    if (u_Data[5].x > u_Data[5].y && r < u_Data[5].x - u_Data[5].y) c = vec3(0.07);
    return c * u_Data[5].w;
}
)glsl";

        const char* GlslDrawVertex = R"glsl(
out vec3 v_Color;
out vec2 v_Corner;
flat out float v_Mode;
out vec3 v_Ref;
out float v_Fade;
flat out float v_Family;

const vec2 Corners[6] = vec2[6](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));

float DepthFade(float w)
{
    return u_Data[9].y > u_Data[9].x ? mix(1.0, 0.25, clamp((w - u_Data[9].x) / (u_Data[9].y - u_Data[9].x), 0.0, 1.0)) : 1.0;
}

void main()
{
    uint id = uint(gl_VertexID);
    v_Color = vec3(0.0);
    v_Corner = vec2(0.0);
    v_Mode = u_Data[8].x;
    v_Ref = vec3(0.0);
    v_Family = 0.0;
    uint n = NodeCount();
    vec3 pos;
    if (u_Data[8].x < 0.5)
    {
        uint edge = id / 2u;
        bool farEnd = (id & 1u) != 0u;
        uvec3 ca;
        uint axis;
        if (u_Data[8].y > 0.5)
        {
            uint per = n * (n - 1u);
            uint plane = edge / per, r = edge % per;
            uint along = r % (n - 1u), u = r / (n - 1u);
            axis = plane == 0u ? 0u : 2u;
            ca = plane == 0u ? uvec3(along, n / 2u, u) : uvec3(u, n / 2u, along);
        }
        else
        {
            uint per = n * n * (n - 1u);
            axis = edge / per;
            uint r = edge % per;
            uint along = r % (n - 1u), u = (r / (n - 1u)) % n, w = r / ((n - 1u) * n);
            ca = axis == 0u ? uvec3(along, u, w) : (axis == 1u ? uvec3(u, along, w) : uvec3(u, w, along));
        }
        uvec3 stepDir = axis == 0u ? uvec3(1, 0, 0) : (axis == 1u ? uvec3(0, 1, 0) : uvec3(0, 0, 1));
        uvec3 cb = ca + stepDir;
        uint ia = NodeIndex(ca), ib = NodeIndex(cb);
        pos = farEnd ? NodeRef(cb) + U[ib].xyz : NodeRef(ca) + U[ia].xyz;
        vec3 e = vec3(stepDir);
        mat3 h = 0.5 * (Sym(NA[ia], NB[ia]) + Sym(NA[ib], NB[ib]));
        v_Color = StrainColor(0.5 * dot(e, h * e), length(0.5 * (NodeRef(ca) + NodeRef(cb))));
    }
    else if (u_Data[8].x < 1.5)
    {
        vec3 r1, r2, v1, v2;
        bool inspiralling = Binary(u_Data[5].x, u_Data[6].x, u_Data[6].y, u_Data[6].z, u_Data[6].w, r1, r2, v1, v2);
        pos = (id / 6u) == 0u ? r1 : r2;
        v_Corner = Corners[id % 6u];
        v_Color = inspiralling ? vec3(0.9, 0.9, 1.0) : vec3(0.35, 0.35, 0.4);
    }
    else
    {
        uint T = uint(u_Data[8].z + 0.5);
        uint Q = (n - 1u) * T;
        uint perSheet = Q * Q * 6u;
        uint sheet = id / perSheet, rem = id % perSheet, quad = rem / 6u;
        vec2 st = (vec2(quad % Q, quad / Q) + (Corners[rem % 6u] * 0.5 + 0.5)) / float(Q);
        float H = u_Data[4].y;
        uint family, layer;
        if (u_Data[8].y > 0.5) { family = 0u; layer = n / 2u; }
        else { family = sheet / n; layer = sheet % n; }
        float lc = -H + float(layer) * u_Data[4].z;
        float a = -H + st.x * 2.0 * H, b = -H + st.y * 2.0 * H;
        vec3 X = family == 0u ? vec3(a, lc, b) : vec3(lc, a, b);
        vec3 u;
        mat3 h;
        NodeInterp(X, u, h);
        pos = X + u;
        v_Ref = X;
        v_Family = float(family);
    }
    mat4 viewProjection = mat4(u_Data[0], u_Data[1], u_Data[2], u_Data[3]);
    vec4 clip = viewProjection * vec4(pos, 1.0);
    v_Fade = DepthFade(clip.w);
    if (u_Data[8].x < 0.5) v_Color *= v_Fade;
    clip.xy += v_Corner * u_Data[7].z * 2.0 / u_Data[7].xy * clip.w;
    gl_Position = clip;
}
)glsl";

        const char* GlslDrawFragment = R"glsl(
in vec3 v_Color;
in vec2 v_Corner;
flat in float v_Mode;
in vec3 v_Ref;
in float v_Fade;
flat in float v_Family;
out vec4 o_Color;

float LineCoverage(float g, float fw)
{
    float dist = abs(fract(g + 0.5) - 0.5) / max(fw, 1e-6);
    return clamp(0.5 * u_Data[7].w + 0.5 - dist, 0.0, 1.0);
}

void main()
{
    if (v_Mode > 0.5 && v_Mode < 1.5)
    {
        if (dot(v_Corner, v_Corner) > 1.0) discard;
        o_Color = vec4(v_Color, 1.0);
        return;
    }
    if (v_Mode < 0.5) { o_Color = vec4(v_Color, 1.0); return; }

    vec3 g = (v_Ref + u_Data[4].y) / u_Data[4].z;
    vec3 fw = fwidth(g);
    float cov1, cov2;
    vec3 e1, e2;
    if (v_Family < 0.5) { cov1 = LineCoverage(g.z, fw.z); e1 = vec3(1, 0, 0); cov2 = LineCoverage(g.x, fw.x); e2 = vec3(0, 0, 1); }
    else                { cov1 = LineCoverage(g.z, fw.z); e1 = vec3(0, 1, 0); cov2 = 0.0; e2 = e1; }
    float alpha = max(cov1, cov2);
    if (alpha < 0.01) discard;
    vec3 u;
    mat3 h;
    NodeInterp(v_Ref, u, h);
    vec3 e = cov1 >= cov2 ? e1 : e2;
    o_Color = vec4(StrainColor(0.5 * dot(e, h * e), length(v_Ref)) * v_Fade, alpha);
}
)glsl";

        void SetVec4(DrawConstants& c, int slot, float x, float y, float z, float w)
        {
            c.data[slot * 4 + 0] = x;
            c.data[slot * 4 + 1] = y;
            c.data[slot * 4 + 2] = z;
            c.data[slot * 4 + 3] = w;
        }

        struct Float4 { float x, y, z, w; };

        void Masses(float q, double& m1, double& m2)
        {
            m1 = 1.0 / (1.0 + q);
            m2 = q / (1.0 + q);
        }
    }

    void GravitationalWaveSimulation::Initialize(Renderer& renderer)
    {
        m_renderer = &renderer;
        if (!renderer.SupportsCompute())
        {
            throw std::runtime_error("Kutlecekim dalgasi simulasyonu compute shader gerektirir (D3D11 veya OpenGL 4.3).");
        }
        const bool hlsl = renderer.GetBackendType() == BackendType::DirectX11;
        const ShaderLanguage language = hlsl ? ShaderLanguage::HLSL : ShaderLanguage::GLSL;

        // Shader kaynakları birleştirilir: ortak ikili yörünge fonksiyonu + çekirdek/çizim.
        static std::string hlslWave, glslWave, hlslDraw, glslDrawVertex, glslDrawFragment;
        static std::string hlslNode, glslNode, hlslRelax, glslRelax;
        hlslWave = std::string(HlslBinary) + HlslWave;
        glslWave = std::string("#version 430 core\n") + GlslBinary + GlslWave;
        hlslNode = std::string(HlslLatticeCommon) + HlslNodeStrain;
        glslNode = std::string("#version 430 core\n") + GlslLatticeCommon + GlslNodeStrain;
        hlslRelax = std::string(HlslLatticeCommon) + HlslRelax;
        glslRelax = std::string("#version 430 core\n") + GlslLatticeCommon + GlslRelax;
        hlslDraw = std::string(HlslBinary) + HlslLatticeCommon + HlslDraw;
        glslDrawVertex = std::string("#version 430 core\n") + GlslBinary + GlslLatticeCommon + GlslDrawCommon + GlslDrawVertex;
        glslDrawFragment = std::string("#version 430 core\n") + GlslLatticeCommon + GlslDrawCommon + GlslDrawFragment;

        m_waveShader = renderer.CreateComputeShader({ language, hlsl ? hlslWave.c_str() : glslWave.c_str(), "GW Linearized Einstein (leapfrog)" });
        m_nodeStrainShader = renderer.CreateComputeShader({ language, hlsl ? hlslNode.c_str() : glslNode.c_str(), "GW Lattice node strain (TT)" });
        m_relaxShader = renderer.CreateComputeShader({ language, hlsl ? hlslRelax.c_str() : glslRelax.c_str(), "GW Lattice embedding (Jacobi)" });

        ShaderDescription draw;
        draw.language = language;
        draw.vertexSource = hlsl ? hlslDraw.c_str() : glslDrawVertex.c_str();
        draw.fragmentOrPixelSource = hlsl ? hlslDraw.c_str() : glslDrawFragment.c_str();
        draw.debugName = "GW Lattice";
        draw.usesVertexInput = false;
        m_drawShader = renderer.CreateShader(draw);
    }

    void GravitationalWaveSimulation::Shutdown()
    {
        for (int i = 0; i < 2; ++i)
        {
            m_current[i].reset();
            m_previous[i].reset();
            m_nodeStrain[i].reset();
            m_nodeDisplacement[i].reset();
            m_probeTickets[i] = 0;
        }
        m_latticeNodes = 0;
        m_waveShader.reset();
        m_nodeStrainShader.reset();
        m_relaxShader.reset();
        m_drawShader.reset();
        m_gridSize = 0;
        m_renderer = nullptr;
    }

    void GravitationalWaveSimulation::Reset(const GravitationalWaveSetup& setup)
    {
        m_setup = setup;
        // 256'lık iş grubuna ve D3D11'in 65535 grup sınırına uyan boyut.
        const uint32_t n = std::clamp<uint32_t>(setup.gridSize / 16 * 16, 32u, 192u);
        m_gridSize = n;
        m_dx = 2.0f * setup.domainHalfSize / static_cast<float>(n);
        m_dt = 0.5f * m_dx;     // CFL: 3B leapfrog için dt <= dx / √3
        m_time = 0.0;
        m_steps = 0;
        m_probe = {};
        m_probeStale = m_probeTickets[0] != 0 || m_probeTickets[1] != 0;
        m_latticeNodes = 0;   // kafes yer değiştirmesi sıfırdan başlar

        const size_t cells = size_t(n) * n * n;
        std::vector<Float4> zeros(cells, Float4{ 0, 0, 0, 0 });
        auto makeBuffer = [&](const char* name) {
            GpuBufferDescription d;
            d.elementSize = sizeof(Float4);
            d.elementCount = static_cast<uint32_t>(cells);
            d.unorderedAccess = true;
            d.initialData = zeros.data();
            d.debugName = name;
            return m_renderer->CreateGpuBuffer(d);
        };
        // Başlangıç verisi: düz uzay (h̄ = 0, ∂t h̄ = 0). Kaynak t = 0'da açıldığı için ilk dalga cephesi
        // sahte başlangıç ışınımı (junk radiation) taşır ve ızgaradan çıkar.
        m_current[0] = makeBuffer("GW h A (n)");
        m_current[1] = makeBuffer("GW h B (n)");
        m_previous[0] = makeBuffer("GW h A (n-1)");
        m_previous[1] = makeBuffer("GW h B (n-1)");
    }

    void GravitationalWaveSimulation::Step(const GravitationalWaveStepSettings& settings)
    {
        if (!IsReady() || settings.paused) return;
        double m1, m2;
        Masses(m_setup.massRatio, m1, m2);
        const float sourceRadius = m_setup.sourceRadiusCells * m_dx;
        const uint32_t cells = m_gridSize * m_gridSize * m_gridSize;
        for (int s = 0; s < settings.stepsPerFrame; ++s)
        {
            ComputeDispatch wave;
            wave.shader = m_waveShader;
            wave.readBuffers[0] = m_current[0];
            wave.readBuffers[1] = m_current[1];
            wave.writeBuffers[0] = m_previous[0];
            wave.writeBuffers[1] = m_previous[1];
            SetVec4(wave.constants, 0, static_cast<float>(m_gridSize), m_dx, m_dt, static_cast<float>(m_time));
            SetVec4(wave.constants, 1, static_cast<float>(m1), static_cast<float>(m2), m_setup.initialSeparation, sourceRadius);
            SetVec4(wave.constants, 2, static_cast<float>(IscoSeparation), 0, 0, 0);
            wave.groupsX = (cells + 255) / 256;
            m_renderer->Dispatch(wave);
            // Yazılan buffer artık n+1 seviyesidir.
            std::swap(m_current[0], m_previous[0]);
            std::swap(m_current[1], m_previous[1]);
            m_time += m_dt;
            ++m_steps;
        }
    }

    void GravitationalWaveSimulation::EnsureLattice(uint32_t nodes, float halfSize)
    {
        if (nodes == m_latticeNodes && halfSize == m_latticeHalfSize && m_nodeDisplacement[0]) return;
        m_latticeNodes = nodes;
        m_latticeHalfSize = halfSize;
        const uint32_t count = nodes * nodes * nodes;
        std::vector<Float4> zeros(count, Float4{ 0, 0, 0, 0 });
        auto makeBuffer = [&](const char* name) {
            GpuBufferDescription d;
            d.elementSize = sizeof(Float4);
            d.elementCount = count;
            d.unorderedAccess = true;
            d.initialData = zeros.data();
            d.debugName = name;
            return m_renderer->CreateGpuBuffer(d);
        };
        m_nodeStrain[0] = makeBuffer("GW lattice h^TT A");
        m_nodeStrain[1] = makeBuffer("GW lattice h^TT B");
        m_nodeDisplacement[0] = makeBuffer("GW lattice u (ping)");
        m_nodeDisplacement[1] = makeBuffer("GW lattice u (pong)");
    }

    void GravitationalWaveSimulation::Draw(const float* viewProjection, uint32_t viewportWidth, uint32_t viewportHeight, float cameraDistance,
        const GravitationalWaveRenderSettings& settings)
    {
        if (!IsReady()) return;
        double m1, m2;
        Masses(m_setup.massRatio, m1, m2);
        // Tek düğüm sayısı: y = 0 (yörünge düzlemi) bir düğüm katmanıdır.
        const uint32_t nodes = static_cast<uint32_t>(std::clamp(settings.latticeNodes, 3, 65)) | 1u;
        const float H = settings.latticeHalfSize;
        const float L = 2.0f * H / static_cast<float>(nodes - 1);
        EnsureLattice(nodes, H);
        const uint32_t nodeCount = nodes * nodes * nodes;
        const uint32_t groups = (nodeCount + 63) / 64;

        // 1) Düğümlerde h^TT.
        ComputeDispatch strain;
        strain.shader = m_nodeStrainShader;
        strain.readBuffers[0] = m_current[0];
        strain.readBuffers[1] = m_current[1];
        strain.writeBuffers[0] = m_nodeStrain[0];
        strain.writeBuffers[1] = m_nodeStrain[1];
        SetVec4(strain.constants, 0, static_cast<float>(m_gridSize), m_dx, static_cast<float>(nodes), H);
        strain.groupsX = groups;
        m_renderer->Dispatch(strain);

        // 2) Gömme: Jacobi yinelemeleri, önceki karenin çözümünden başlar (sıcak başlangıç).
        // κ: L² ölçeğinde küçük sabitleme; yalnızca katı cisim hareketini (öteleme/dönme) bastırır.
        const int iterations = std::clamp(settings.relaxIterations, 0, 256);
        for (int it = 0; it < iterations; ++it)
        {
            ComputeDispatch relax;
            relax.shader = m_relaxShader;
            relax.readBuffers[0] = m_nodeDisplacement[0];
            relax.readBuffers[1] = m_nodeStrain[0];
            relax.readBuffers[2] = m_nodeStrain[1];
            relax.writeBuffers[0] = m_nodeDisplacement[1];
            SetVec4(relax.constants, 0, static_cast<float>(nodes), L, settings.amplification, 0.002f);
            relax.groupsX = groups;
            m_renderer->Dispatch(relax);
            std::swap(m_nodeDisplacement[0], m_nodeDisplacement[1]);
        }

        ProceduralDraw draw;
        draw.shader = m_drawShader;
        draw.buffers[0] = m_nodeDisplacement[0];
        draw.buffers[1] = m_nodeStrain[0];
        draw.buffers[2] = m_nodeStrain[1];
        std::copy(viewProjection, viewProjection + 16, draw.constants.data.begin());
        const int tessellation = std::clamp(settings.sheetTessellation, 1, 16);
        SetVec4(draw.constants, 4, static_cast<float>(nodes), H, L, settings.amplification);
        SetVec4(draw.constants, 5, static_cast<float>(m_time), static_cast<float>(IscoTime()), settings.strainColorGain, settings.brightness);
        SetVec4(draw.constants, 6, static_cast<float>(m1), static_cast<float>(m2), m_setup.initialSeparation, static_cast<float>(IscoSeparation));
        SetVec4(draw.constants, 7, static_cast<float>(std::max(1u, viewportWidth)), static_cast<float>(std::max(1u, viewportHeight)),
            settings.bodySizePx, std::max(0.5f, settings.lineWidthPx));
        const float extent = H * 1.732f;
        if (settings.depthCue)
            SetVec4(draw.constants, 9, std::max(0.0f, cameraDistance - extent), cameraDistance + extent, 0, 0);

        if (settings.mode == GravitationalWaveLatticeMode::Lines)
        {
            SetVec4(draw.constants, 8, 0.0f, settings.orbitalPlaneOnly ? 1.0f : 0.0f, 0, 0);
            // Opak: üst üste binen kenarlar toplanıp beyaza doymasın, gerilme rengi okunabilsin.
            draw.state = { DepthMode::Disabled, BlendMode::Opaque, false };
            draw.topology = PrimitiveTopology::Lines;
            const uint32_t edges = settings.orbitalPlaneOnly ? 2 * nodes * (nodes - 1) : 3 * nodes * nodes * (nodes - 1);
            draw.vertexCount = edges * 2;
        }
        else
        {
            SetVec4(draw.constants, 8, 2.0f, settings.orbitalPlaneOnly ? 1.0f : 0.0f, static_cast<float>(tessellation), 0);
            // Çizgi kapsaması (coverage) alfa olarak karışır; çizgi dışındaki pikseller atılır.
            draw.state = { DepthMode::Disabled, BlendMode::Alpha, false };
            draw.topology = PrimitiveTopology::Triangles;
            const uint32_t Q = (nodes - 1) * static_cast<uint32_t>(tessellation);
            const uint32_t sheets = settings.orbitalPlaneOnly ? 1 : 2 * nodes;
            draw.vertexCount = sheets * Q * Q * 6;
        }
        m_renderer->DrawProcedural(draw);

        // İki kara deliğin konum işaretçisi (ışık yaymazlar; yalnızca konumu gösterir).
        ProceduralDraw bodies = draw;
        SetVec4(bodies.constants, 8, 1.0f, 0, 0, 0);
        bodies.state = { DepthMode::Disabled, BlendMode::Alpha, false };
        bodies.topology = PrimitiveTopology::Triangles;
        bodies.vertexCount = 12;
        m_renderer->DrawProcedural(bodies);
    }

    double GravitationalWaveSimulation::Separation(double t) const
    {
        double m1, m2;
        Masses(m_setup.massRatio, m1, m2);
        const double M = m1 + m2, mu = m1 * m2 / M, k = 256.0 / 5.0 * mu * M * M;
        const double a0 = m_setup.initialSeparation;
        return std::pow(std::max(a0 * a0 * a0 * a0 - k * t, std::pow(IscoSeparation, 4.0)), 0.25);
    }

    double GravitationalWaveSimulation::OrbitalFrequency(double t) const
    {
        const double a = Separation(t);
        return std::sqrt(1.0 / (a * a * a));
    }

    double GravitationalWaveSimulation::IscoTime() const
    {
        double m1, m2;
        Masses(m_setup.massRatio, m1, m2);
        const double M = m1 + m2, mu = m1 * m2 / M, k = 256.0 / 5.0 * mu * M * M;
        const double a0 = std::max<double>(m_setup.initialSeparation, IscoSeparation);
        return (a0 * a0 * a0 * a0 - std::pow(IscoSeparation, 4.0)) / k;
    }

    namespace
    {
        // Ölçüm noktası +y ekseninde (yörünge düzlemine dik, ikili yüzü dönük): n̂ = ŷ, h+ = ½(h̄xx - h̄zz), h× = h̄xz.
        uint32_t ProbeIndex(uint32_t n, float dx, float halfSize, float& y)
        {
            const float radius = 0.75f * halfSize;
            const uint32_t j = std::min(n - 2, static_cast<uint32_t>(radius / dx + 0.5f * n));
            y = (static_cast<float>(j) + 0.5f - 0.5f * n) * dx;
            return n / 2 + n * (j + n * (n / 2));
        }
    }

    void GravitationalWaveSimulation::RequestProbe()
    {
        if (!IsReady() || m_probeTickets[0] != 0 || m_probeTickets[1] != 0) return;
        float y;
        const uint32_t idx = ProbeIndex(m_gridSize, m_dx, m_setup.domainHalfSize, y);
        m_probeTickets[0] = m_renderer->BeginReadback(m_current[0], idx, 1);
        m_probeTickets[1] = m_renderer->BeginReadback(m_current[1], idx, 1);
        m_probeRequestTime = m_time;
        const float x = 0.5f * m_dx;
        m_probeRequestRadius = std::sqrt(2.0f * x * x + y * y);
        m_probeStale = false;
    }

    void GravitationalWaveSimulation::PollProbe()
    {
        if (!IsReady() || m_probeTickets[0] == 0 && m_probeTickets[1] == 0) return;
        static Float4 data[2];
        for (int k = 0; k < 2; ++k)
            if (m_probeTickets[k] != 0 && m_renderer->TryCompleteReadback(m_probeTickets[k], &data[k])) m_probeTickets[k] = 0;
        if (m_probeTickets[0] != 0 || m_probeTickets[1] != 0) return;
        if (m_probeStale) { m_probeStale = false; return; }
        const float hPlus = 0.5f * (data[0].x - data[0].z);
        const float hCross = data[1].x;
        const double r = m_probeRequestRadius;

        double m1, m2;
        Masses(m_setup.massRatio, m1, m2);
        const double mu = m1 * m2;   // M = 1
        const double retarded = m_probeRequestTime - r;
        m_probe.radius = static_cast<float>(r);
        m_probe.simulatedAmplitude = std::sqrt(hPlus * hPlus + hCross * hCross);
        m_probe.waveArrived = retarded > 0.0;
        m_probe.quadrupoleAmplitude = m_probe.waveArrived && retarded < IscoTime()
            ? static_cast<float>(4.0 * mu / (Separation(retarded) * r)) : 0.0f;
    }
}

// Kaynak: NebulaTests (atmosphere). Atmosfer güneş geçirgenliği tablosu (Bruneton & Neyret 2008; eşleme Bruneton 2017)
#include "TestRegistry.h"
#include "Engine/Graphics/Pbr/PbrRenderer.h"
#include "Engine/Graphics/Pbr/AtmosphereShaders.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

namespace
{
using namespace Nebula::Pbr;
static int g_fail = 0;
static void Check(bool ok, const char* what, double got = 0, double lim = 0)
{ std::printf("  %s: %s  (%.4g, sınır %.4g)\n", ok ? "tamam" : "HATA", what, got, lim); if (!ok) ++g_fail; }

// Dünya: Scene.h AtmosphereComponent varsayılanları.
static AtmosphereSettings Earth()
{
    AtmosphereSettings s;
    s.enabled = true;
    s.equatorialRadius = 6378137.0; s.polarRadius = 6356752.3; s.height = 100000.0f;
    s.rayleigh[0] = 5.802e-6f; s.rayleigh[1] = 13.558e-6f; s.rayleigh[2] = 33.1e-6f;
    s.rayleighHeight = 8000.0f; s.mieScattering = 3.996e-6f; s.mieExtinction = 4.40e-6f; s.mieHeight = 1200.0f;
    return s;
}

// Shader'daki AtmoSunTransmittance eşlemesinin (r, μ) → uv çift duyarlık kopyası.
static void ForwardUv(const AtmosphereSettings& s, double r, double mu, double& u, double& v)
{
    const double b = s.equatorialRadius, top = b + s.height, h = r - b, ht = s.height;
    const double H = std::sqrt(ht * (2.0 * b + ht)), rho = std::sqrt(h * (2.0 * b + h));
    const double disc = (top - r) * (top + r) + r * r * mu * mu;
    const double d = mu > 0.0 ? (top - r) * (top + r) / (r * mu + std::sqrt(disc)) : -r * mu + std::sqrt(disc);
    const double dMin = top - r, dMax = rho + H;
    const double xMu = (d - dMin) / (dMax - dMin), xR = rho / H;
    u = 0.5 / AtmosphereLutWidth + xMu * (1.0 - 1.0 / AtmosphereLutWidth);
    v = 0.5 / AtmosphereLutHeight + xR * (1.0 - 1.0 / AtmosphereLutHeight);
}

// Bağımsız sayısal integral (çok ince orta nokta kuralı): r'den μ yönünde üst sınıra optik derinlik.
static void DirectOpticalDepth(const AtmosphereSettings& s, double r, double mu, double& odR, double& odM)
{
    const double top = s.equatorialRadius + s.height;
    const double d = -r * mu + std::sqrt(r * r * (mu * mu - 1.0) + top * top);
    const int n = 200000;
    odR = odM = 0.0;
    for (int k = 0; k < n; ++k)
    {
        const double t = (k + 0.5) * d / n;
        const double h = std::sqrt(t * t + 2.0 * r * mu * t + r * r) - s.equatorialRadius;
        odR += std::exp(-h / s.rayleighHeight) * d / n;
        odM += std::exp(-h / s.mieHeight) * d / n;
    }
}

static int Run(int, char**)
{
    const AtmosphereSettings s = Earth();
    std::vector<float> table;
    ComputeTransmittanceTable(s, table);
    auto at = [&](int i, int j, int c) { return double(table[(size_t(j) * AtmosphereLutWidth + i) * 3 + c]); };

    std::printf("[1] Dikey sütun: yerden tepeye, kapalı biçim H(1 − e^{−Z/H})\n");
    {
        double r, mu;
        TransmittanceTexelToRMu(s, 0, 0, r, mu);
        Check(std::fabs(r - s.equatorialRadius) < 1e-6 && std::fabs(mu - 1.0) < 1e-12, "texel (0, 0) = yer, tepe yönü", r - s.equatorialRadius, 1e-6);
        const double Z = s.height;
        const double odR = s.rayleighHeight * (1.0 - std::exp(-Z / s.rayleighHeight));
        const double odM = s.mieHeight * (1.0 - std::exp(-Z / s.mieHeight));
        double worst = 0.0;
        for (int c = 0; c < 3; ++c)
        {
            const double expected = s.rayleigh[c] * odR + s.mieExtinction * odM;
            worst = std::max(worst, std::fabs(-std::log(at(0, 0, c)) - expected) / expected);
        }
        Check(worst < 2e-3, "optik derinlik göreli hata (yamuk 500 adım, Mie ölçeği 1,2 km)", worst, 2e-3);
    }

    std::printf("[2] Eğik ışınlar: bağımsız ince integralle karşılaştırma\n");
    {
        double worst = 0.0;
        const int samples[][2] = { { 10, 0 }, { 128, 0 }, { 255, 0 }, { 60, 20 }, { 200, 40 }, { 255, 63 } };
        for (const auto& ij : samples)
        {
            double r, mu, odR, odM;
            TransmittanceTexelToRMu(s, ij[0], ij[1], r, mu);
            DirectOpticalDepth(s, r, mu, odR, odM);
            for (int c = 0; c < 3; ++c)
            {
                const double expected = std::exp(-(s.rayleigh[c] * odR + s.mieExtinction * odM));
                worst = std::max(worst, std::fabs(at(ij[0], ij[1], c) - expected));
            }
        }
        Check(worst < 2e-3, "geçirgenlik mutlak hata", worst, 2e-3);
    }

    std::printf("[3] Shader eşlemesi tablonun tersi: texel merkezi → (r, μ) → uv\n");
    {
        double worst = 0.0;
        for (int j = 0; j < AtmosphereLutHeight; j += 7)
            for (int i = 0; i < AtmosphereLutWidth; i += 13)
            {
                double r, mu, u, v;
                TransmittanceTexelToRMu(s, i, j, r, mu);
                ForwardUv(s, r, mu, u, v);
                worst = std::max({ worst, std::fabs(u * AtmosphereLutWidth - (i + 0.5)), std::fabs(v * AtmosphereLutHeight - (j + 0.5)) });
            }
        Check(worst < 1e-6, "texel sapması", worst, 1e-6);
    }

    std::printf("[4] Fiziksel tutarlılık: tepe yönünden ufka geçirgenlik azalır; yükseldikçe artar\n");
    {
        bool monotoneMu = true, monotoneR = true;
        for (int j = 0; j < AtmosphereLutHeight; ++j)
            for (int i = 1; i < AtmosphereLutWidth; ++i)
                if (at(i, j, 2) > at(i - 1, j, 2) + 1e-6) monotoneMu = false;
        for (int j = 1; j < AtmosphereLutHeight; ++j)
            if (at(0, j, 2) < at(0, j - 1, 2) - 1e-6) monotoneR = false;
        Check(monotoneMu, "μ azaldıkça T azalır (mavi kanal)");
        Check(monotoneR, "tepe yönünde yükseldikçe T artar");
        Check(at(0, 0, 2) < at(0, 0, 0), "mavi, kırmızıdan çok söner (Rayleigh λ⁻⁴)", at(0, 0, 2), at(0, 0, 0));
    }

    std::printf("Sonuç: %s (%d başarısız)\n", g_fail == 0 ? "TAMAM" : "HATA", g_fail);
    return g_fail == 0 ? 0 : 1;
}
}

NEBULA_TEST(atmosphere, "Atmosfer güneş geçirgenliği tablosu (Bruneton 2008/2017)", Run, false)

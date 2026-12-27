#pragma once

// Ortam ışığı yoklaması (environment probe): odak noktasında (kamera hedefi, ör. araç) bütün yönlerden gelen ışınım,
// küresel harmonik (SH, l ≤ 2, 9 katsayı) olarak. Yüzey shader'ı bundan yayınık ışınımı ve kaba aynasal ortam ışığını
// hesaplar; gökyüzü/zemin yarıküre yaklaşımının (sabit iki renk) yerini alır.
//
// 1) Işınım haritası (128×64 eşdikdörtgen, dünya eksenleri, kutup +Y): her yön için atmosferin içe saçtığı ışık
//    (AtmosphereShaders.h AtmoScatter, Nishita 1993 tek saçılma) ve ışın gezegene çarpıyorsa yerin yansıttığı güneş:
//      L_yer = (ρ/π) · E_güneş · max(n·s, 0) · T_güneş(yer),  kameraya T(ışın) ile süzülüp eklenir.
//    Doğrudan güneş diski haritaya girmez (yüzey shader'ı güneşi ayrıca, gölgesiyle hesaplar).
//    YAKLAŞIK YÖNTEM: yerin yansıtma oranı her yerde aynı, gezegenin Bond albedosu ρ (Dünya 0,30; bulutlar dahil
//    ortalama — uzay aracı ısıl çözümlemesinin "albedo akısı" modeli, Gilmore, "Spacecraft Thermal Control Handbook"
//    2. bs. §2). Yerel değişim (okyanus/bulut/kar) yoktur.
// 2) İzdüşüm (9×1): L_lm = Σ L(ω) Y_lm(ω) ΔΩ, ΔΩ = (2π/W)(π/H) sin θ (Ramamoorthi & Hanrahan 2001, "An Efficient
//    Representation for Irradiance Environment Maps", denk. 3 ve 10; gerçek SH sabitleri aynı makaleden).
// 3) Yüzeyde ışınım E(n) = Σ Â_l L_lm Y_lm(n), Â0 = π, Â1 = 2π/3, Â2 = π/4 (aynı makale denk. 8, 12). Yayınık
//    ışık = (taban/π) E(n).
// 4) Aynasal ortam: GGX ile önceden süzülmüş ortam haritası ("split sum", Karis 2013, "Real Shading in Unreal Engine 4"):
//      L̄(R, r) = Σ L(l_i)(n·l_i) / Σ (n·l_i),  h_i ~ GGX(α = r²), n = v = R;  yüzeyde L̄ · (F0 A + B).
//    n = v = R yöntemin kendi varsayımıdır: sıyırma açılarındaki uzamış yansıma yoktur. Örnekler Fibonacci dizisindendir.
//    Atlas: SpecularLayers katman alt alta (pürüzlülük 0 … 1), her satırın iki ucunda birer sarma tekseli (φ dikişi).
// Çıktı: 9×1 RGBA32F (texel k = L_k, rgb), t12 / u_EnvSH; süzülmüş atlas RGBA16F × SpecularScale, t13 / u_EnvSpecular.
// PBR kare sabiti f[45].y = 1.

#include "../Renderer/Renderer.h"

#include <array>
#include <memory>

namespace Nebula
{
    class EnvironmentProbe
    {
    public:
        static constexpr uint32_t Width = 128, Height = 64;
        static constexpr uint32_t SpecularLayers = 6;
        static constexpr uint32_t SpecularWidth = Width + 2, SpecularHeight = Height * SpecularLayers;

        void Initialize(Renderer& renderer);
        void Shutdown();

        // atmoVec: AtmosphereShaders.h düzeni (A0..A4, çizim uzayı). origin: yoklama noktası (çizim uzayı).
        // sun: güneş ışınımı (doğrusal rgb). lut: güneş geçirgenliği tablosu.
        void Render(Renderer& renderer, const float atmoVec[5][4], const float sunDir[3], const float sun[3], const float origin[3],
            float groundAlbedo, const std::shared_ptr<Texture>& lut);

        const std::shared_ptr<RenderTarget>& Coefficients() const { return m_coefficients; }
        const std::shared_ptr<RenderTarget>& Radiance() const { return m_radiance; }
        const std::shared_ptr<RenderTarget>& Specular() const { return m_specular; }

    private:
        std::shared_ptr<Shader> m_radianceShader, m_rowShader, m_sumShader, m_prefilterShader;
        std::shared_ptr<RenderTarget> m_radiance, m_rows, m_coefficients, m_specular;
        std::array<float, DrawConstants::VectorCount * 4> m_lastInputs{};   // son hesabın girdileri
        std::shared_ptr<Texture> m_lastLut;
        bool m_rendered = false;
    };

    // CPU başvurusu (testler): eşdikdörtgen ışınım haritasından 9 katsayı ve ışınım E(n).
    void ProjectSh9(const float* radianceRgba, uint32_t width, uint32_t height, float coefficients[9][3]);
    void EvaluateShIrradiance(const float coefficients[9][3], const float n[3], float out[3]);
}

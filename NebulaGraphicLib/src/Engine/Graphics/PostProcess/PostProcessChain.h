#pragma once

// HDR post-process zinciri: sahne -> (MSAA resolve) -> bloom -> ton eşleme -> sRGB -> back buffer.
//
// Kaynaklar:
//  - Bloom aşağı/yukarı örnekleme zinciri, 13 dokunuşlu aşağı örnekleme filtresi, 3x3 çadır (tent)
//    yukarı örnekleme ve Karis ortalaması:
//    J. Jimenez, "Next Generation Post Processing in Call of Duty: Advanced Warfare", SIGGRAPH 2014.
//  - Yumuşak dizli (soft knee) parlaklık eşiği: Unity Post Processing Stack, Bloom "Prefilter" (QuadraticThreshold).
//  - ACES yaklaşık ton eşleme: K. Narkowicz, "ACES Filmic Tone Mapping Curve", 2015.
//  - Reinhard ton eşleme (parlaklık tabanlı): E. Reinhard ve ark., "Photographic Tone Reproduction
//    for Digital Images", SIGGRAPH 2002, denklem (3).
//  - Doğrusal -> sRGB dönüşümü: IEC 61966-2-1 (sRGB) parçalı transfer fonksiyonu.

#include "../Renderer/Renderer.h"

#include <memory>
#include <vector>

namespace Nebula
{
    enum class ToneMapper
    {
        None,      // [0,1]'e kırpma
        Reinhard,
        AcesFitted
    };

    struct PostProcessSettings
    {
        bool bloomEnabled = true;
        // Eşik ilk (yarım çözünürlük) kademede uygulanır; 1 piksellik çizgiler orada ~1/4'e seyrelir,
        // bu yüzden tel kafes için düşük eşik ve yüksekçe yoğunluk varsayılandır.
        float bloomThreshold = 0.25f;  // bu parlaklığın üstündeki ışık bloom'a katılır (doğrusal HDR)
        float bloomSoftKnee = 0.5f;    // [0,1]: yumuşak geçiş genişliği eşiğin oranı olarak (diz = eşik * oran)
        float bloomIntensity = 1.5f;   // bloom'un sahneye eklenme ağırlığı
        float bloomRadius = 1.0f;      // yukarı örnekleme çadır filtresinin yarıçapı (kaynak texel cinsinden)
        int bloomMaxLevels = 6;        // aşağı örnekleme zincirinin en fazla kademe sayısı
        ToneMapper toneMapper = ToneMapper::AcesFitted;
        float exposure = 1.0f;         // el ile pozlama (otomatik pozlamada üstüne çarpan: pozlama dengelemesi)

        // Otomatik pozlama (göz uyumu): histogram ölçümü + üstel uyum (PostProcessChain.cpp). Açıkken sahne ön
        // pozlamalıdır: ışık veren shader'lar çıktıyı Exposure() dokusundaki E ile çarpar (Lagarde & de Rousiers 2014,
        // "Moving Frostbite to PBR" §5.1); kaplamalar (çizgiler, işaretler) çarpılmaz, ekranda sabit kalır.
        bool autoExposure = false;
        float exposureKey = 0.18f;           // orta gri (Reinhard ve ark. 2002)
        float exposureMinLog2 = -26.0f;      // histogram aralığı, log2 ışıklılık (altı ölçüme girmez: boşluk, ışıksız yer)
        float exposureMaxLog2 = 6.0f;
        bool exposureCenterWeighted = false; // merkez ağırlıklı ölçüm (Gauss, σ kısa kenara göre)
        float exposureCenterSigma = 0.25f;
        float exposureLowPercent = 0.0f;     // yüzdelik penceresi (varsayılan: aralıktaki bütün pikseller)
        float exposureHighPercent = 1.0f;
        float exposureMinEV = -4.0f;         // log2 E sınırları
        float exposureMaxEV = 18.0f;         // ≈ gece kent ışığının orta griye çıktığı pozlama (karanlık uyumun sınırı)
        float adaptationBrighten = 1.5f;     // s: karanlığa uyum (pozlama artar)
        float adaptationDarken = 0.4f;       // s: aydınlığa uyum (pozlama azalır)
        float deltaTime = 0.0f;              // s: bu karenin süresi
    };

    class PostProcessChain
    {
    public:
        void Initialize(Renderer& renderer);
        // Pencere boyutu veya MSAA örnek sayısı değişince hedefleri yeniden oluşturur.
        void Resize(uint32_t width, uint32_t height, uint32_t sampleCount);
        void Shutdown();

        // Sahne çizimini HDR hedefe yönlendirir. clearColorLinear doğrusal renk uzayındadır.
        void BeginScene(const float clearColorLinear[4]);
        // Sahneyi işler ve sonucu output hedefine yazar (nullptr: pencerenin back buffer'ı; UI bundan sonra çizilir).
        // Düzenleyicinin sahne penceresi için output, görüntü alanı boyutunda tek örnekli RGBA8 bir hedeftir.
        void Finish(const PostProcessSettings& settings, const std::shared_ptr<RenderTarget>& output = nullptr);

        // Bu karenin ön pozlama değeri (1×1 RGBA32F, r = log2 E); otomatik pozlama kapalıysa ya da henüz ölçülmediyse boş.
        // Sahne çizimi bunu okur (FrameConstants::exposure); Finish bir sonraki karenin değerini öteki hedefe yazar.
        std::shared_ptr<RenderTarget> Exposure(const PostProcessSettings& settings) const;

        uint32_t GetSampleCount() const { return m_sampleCount; }
        size_t GetBloomLevelCount() const { return m_bloomLevels.size(); }

    private:
        Renderer* m_renderer = nullptr;
        std::shared_ptr<Shader> m_downsampleShader;
        std::shared_ptr<Shader> m_upsampleShader;
        std::shared_ptr<Shader> m_compositeShader;
        std::shared_ptr<Shader> m_logLumShader;
        std::shared_ptr<Shader> m_histogramShader;
        std::shared_ptr<Shader> m_adaptShader;
        std::shared_ptr<RenderTarget> m_logLum;
        std::shared_ptr<RenderTarget> m_histogram;
        std::shared_ptr<RenderTarget> m_exposure[2];
        int m_exposureIndex = 0;
        bool m_exposureReset = true;

        std::shared_ptr<RenderTarget> m_scene;          // MSAA olabilir, derinlikli
        std::shared_ptr<RenderTarget> m_sceneResolved;  // tek örnekli (yalnızca MSAA varsa)
        std::vector<std::shared_ptr<RenderTarget>> m_bloomLevels; // 1/2, 1/4, 1/8 ... çözünürlük

        uint32_t m_width = 0;
        uint32_t m_height = 0;
        uint32_t m_sampleCount = 1;
    };
}

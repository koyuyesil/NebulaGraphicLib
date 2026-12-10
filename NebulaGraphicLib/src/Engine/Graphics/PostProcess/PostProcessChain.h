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
        float exposure = 1.0f;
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

        uint32_t GetSampleCount() const { return m_sampleCount; }
        size_t GetBloomLevelCount() const { return m_bloomLevels.size(); }

    private:
        Renderer* m_renderer = nullptr;
        std::shared_ptr<Shader> m_downsampleShader;
        std::shared_ptr<Shader> m_upsampleShader;
        std::shared_ptr<Shader> m_compositeShader;

        std::shared_ptr<RenderTarget> m_scene;          // MSAA olabilir, derinlikli
        std::shared_ptr<RenderTarget> m_sceneResolved;  // tek örnekli (yalnızca MSAA varsa)
        std::vector<std::shared_ptr<RenderTarget>> m_bloomLevels; // 1/2, 1/4, 1/8 ... çözünürlük

        uint32_t m_width = 0;
        uint32_t m_height = 0;
        uint32_t m_sampleCount = 1;
    };
}

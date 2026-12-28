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
//  - AgX ton eşleme: T. Sobotka, "AgX" (2022; Blender 4.0 görüntü dönüşümü); 6. derece polinom sigmoid yaklaşımı
//    B. Wrensch, "Minimal AgX Implementation" (2023). Parlak ve doygun renkler (alev, Güneş) beyaza sıçramadan,
//    tonu korunarak doyar.
//  - Khronos PBR Neutral ton eşleme: E. Lalish, Khronos 3D Commerce "PBR Neutral" (2024).
//  - Algılayıcı modelleri (SensorModel):
//      Kamera: pozlama değeri EV100 = log2(N²/t · 100/S) (ISO 12232), ölçümle EV100 = log2(L̄ S/K), K = 12,5 (ISO 2720);
//      doygunluk tabanlı duyarlıkla pozlama H = 1/(1,2 · 2^EV100) (Lagarde & de Rousiers 2014, "Moving Frostbite to PBR"
//      §5.1). Merceğin saçılımı (bloom) enerji korunumludur (Jimenez 2014: karışım, eşik yok).
//      Göz: uyum anahtarı a(L̄) = 1,03 − 2/(2 + log10(L̄ + 1)) (Krawczyk, Myszkowski & Seidel 2005, denk. 11), karanlığa
//      yavaş, aydınlığa hızlı uyum; düşük ışıkta çubuk hücre görmesi (skotopik): renk doygunluğu azalır, mavi kayar
//      (Krawczyk ve ark. 2005 §4.2; skotopik ışıklılık Larson, Rushmeier & Piatko 1997, denk. 3).
//    İkisi de sahnenin fiziksel ışıklılık ölçeğini (luminanceScale, cd/m² / sahne birimi) ister; yoksa eski anahtar
//    (Reinhard ve ark. 2002) yöntemi kullanılır.

#include "../Renderer/Renderer.h"

#include <memory>
#include <string>
#include <vector>

namespace Nebula
{
    enum class ToneMapper
    {
        None,      // [0,1]'e kırpma
        Reinhard,
        AcesFitted,
        AgX,
        PbrNeutral
    };

    // Görüntüyü oluşturan algılayıcı. Fizik motorunun "gözlemcisi": aynı sahne bir kameraya ya da insan gözüne göre
    // pozlanır. (İleride: kızılötesi/termal, radyo — bkz. Roadmap.)
    enum class SensorModel
    {
        Key,       // eski: Reinhard anahtarı (fiziksel birim gerekmez)
        Camera,    // dijital kamera: ISO 2720 ölçümü ya da elle diyafram/enstantane/ISO
        Eye        // insan gözü: uyum anahtarı, asimetrik uyum, skotopik görme
    };

    const char* ToneMapperName(ToneMapper t);
    const char* SensorModelName(SensorModel s);
    bool ParseToneMapper(const std::string& text, ToneMapper& out);
    bool ParseSensorModel(const std::string& text, SensorModel& out);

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
        // Enerji korunumlu bloom (fiziksel kip): sonuç = karışım(sahne, bulanık, bloomStrength); eşik uygulanmaz. Merceğin
        // ve gözün saçılım çekirdeğinin yaklaşığıdır (Jimenez 2014). false: eşikli, eklemeli (tel kafes parıltısı).
        bool bloomEnergyConserving = false;
        float bloomStrength = 0.04f;
        ToneMapper toneMapper = ToneMapper::AcesFitted;
        float exposure = 1.0f;         // el ile pozlama (otomatik pozlamada üstüne çarpan: pozlama dengelemesi)

        // Algılayıcı (bkz. SensorModel). luminanceScale > 0 değilse Camera/Eye de Key gibi davranır.
        SensorModel sensor = SensorModel::Key;
        float luminanceScale = 0.0f;         // cd/m² / sahne ışıklılık birimi (sahne: Güneş aydınlığı lx / güneş şiddeti)
        bool cameraManual = false;           // true: ölçüm yok, EV100 diyafram/enstantane/ISO'dan
        // Gelen ışık ölçümü (ISO 2720, düz alıcı C = 250): kameradaki aydınlık (lx). ≥ 0 ise otomatik kamera pozlaması
        // EV100 = log2(E · 100 / 250) hedefine uyum süresiyle yaklaşır; < 0: yansıyan ölçüm (kadraj histogramı).
        float incidentIlluminance = -1.0f;
        float cameraAperture = 8.0f;         // N (f sayısı)
        float cameraShutter = 1.0f / 250.0f; // s
        float cameraIso = 100.0f;
        // En düşük EV100: gerçek zamanlı videonun sınırı f/1,4, 1/30 s (kare süresi), ISO 12800 → log2(N²/t · 100/S) = −1,1.
        float cameraMinEV100 = -1.1f, cameraMaxEV100 = 21.0f;
        float cameraAdaptation = 0.5f;       // s: otomatik pozlamanın zaman sabiti (iki yöne)
        float eyeMinEV100 = -6.0f, eyeMaxEV100 = 16.0f;   // gözün uyum aralığı (karanlık uyum sınırı, gündüz üst sınırı)
        bool eyeScotopic = true;             // düşük ışıkta çubuk hücre görmesi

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

        // Göz parlaması (Spencer ve ark. 1995): ekranın gösteremediği parlaklığın gözde saçılımı. Sahnenin açısal ölçeği
        // için kameranın yarım görüş açılarının tanjantı gerekir (dikey, yatay).
        bool glare = false;
        float tanHalfFovX = 0.0f, tanHalfFovY = 0.0f;
    };

    // Ton eşleyicinin ekran beyazına (çıktı ≈ 1) vardığı pozlanmış doğrusal değer: bu değerin üstü ekranda gösterilemez.
    float ToneMapperWhite(ToneMapper t);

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
        // log2 E ↔ EV100 (luminanceScale = s): E = s / (1,2 · 2^EV100).
        static float EV100FromLog2E(float log2E, float luminanceScale);
        static float Log2EFromEV100(float ev100, float luminanceScale);

        // Son Finish'in tek örnekli HDR sahnesi (ön pozlamalı doğrusal ışıklılık; ton eşlemesiz). Yakalama ve tanı için.
        std::shared_ptr<RenderTarget> SceneColor() const { return m_sampleCount > 1 ? m_sceneResolved : m_scene; }
        // Son yazılan pozlama değeri: logE (sahneye uygulanan ön pozlama, log2), logL (ölçülen log2 ışıklılık). Eşzamanlı okuma.
        bool ReadExposure(float& logE, float& logL) const;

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
        std::shared_ptr<Shader> m_glareExcessShader, m_glareTilesShader, m_glareShader, m_glareAddShader;
        std::shared_ptr<RenderTarget> m_glareHalf, m_glareExcess, m_glareTiles, m_glare;   // 1/2, 1/8, 1/64, 1/4 çözünürlük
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

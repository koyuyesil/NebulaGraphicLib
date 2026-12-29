#pragma once

// Yakalama senaryosu: kısa, belirlenimci görsel test ve veri üretimi (görüntü + telemetri).
//
// Senaryo (JSON) bir sahneyi açar, simülasyonu çizim yapmadan sabit adımla istenen ana kadar ilerletir, kamerayı
// verilen açıya koyar, pozlama ve arazi akışı yerleşene dek simülasyonu dondurup kareyi çizer, ardından ekranı
// (arayüzsüz) PNG'ye, isteğe bağlı ton eşlemesiz HDR sahneyi PFM'ye, durumu JSON'a yazar. Aynı çıktı yapay öğrenme
// veri kümesi olarak da kullanılır: her çekim için <ad>.png, <ad>.json ve bütün çekimlerin satır satır özeti
// manifest.jsonl (JSON Lines).
//
// Biçim:
//   {
//     "name": "kalkis-yakin",
//     "scene": "Scenes/Kalkis.nscene",     // --scene verilmezse bu
//     "output": "captures/kalkis",                    // içerik köküne göreli ya da mutlak
//     "width": 1280, "height": 720,                   // pencere istemci boyutu (verilmezse ayardaki)
//     "step": 0.05,                                   // s: hızlı ilerletmede bir güncellemenin süresi (≤ 0,1)
//     "settleFrames": 30,                             // donmuş karede çizilen kare sayısı (pozlama, arazi)
//     "exposureStep": 0.5,                            // s: donmuş karelerde pozlama uyumunun gördüğü süre
//     "hdr": false,                                   // true: <ad>.pfm (doğrusal, ön pozlamalı; json'da logE)
//     "sensor": "camera",                             // varsayılan algılayıcı: camera | eye (PostProcessChain.h)
//     "toneMapper": "agx",                            // agx | pbrneutral | aces | reinhard | none
//     "shots": [
//       { "name": "bsm", "time": 126.4, "lead": 1.0,  // lead: son 'lead' saniye çizimle canlı ilerler
//         "camera": { "yaw": 40, "pitch": 5, "distance": 120, "fov": 40, "target": "SLS" },
//         "sensor": "eye" },
//       { "name": "ankara-ay", "time": 0.0, "lead": 0,  // gökyüzü doğrulama (Scenes/Test/GokyuzuDogrulama.nscene)
//         "site": { "latitude": 39.93, "longitude": 32.85, "height": 2, "utc": "2026-12-20T18:00:00Z", "label": "Ankara" },
//         "look": { "body": "Ay" },                    // ya da { "azimuth": 180, "altitude": 30 }
//         "camera": { "fov": 40 } }
//     ]
//   }
// Çekimler zaman sırasıyla işlenir (zaman geri alınmaz; daha erken bir an için yeni senaryo gerekir).

#include "../Core/Json.h"

#include <functional>
#include <string>
#include <vector>

namespace Nebula { struct VehicleObservation; class Scene; struct Entity; }

namespace NebulaApp
{
    struct CaptureCamera
    {
        bool set = false;
        float yawDeg = 0.0f, pitchDeg = 0.0f, distance = 0.0f, fovDeg = 0.0f;   // 0: değiştirme (fovDeg, distance)
        std::string target;                                                    // boş: oyunun kamera hedefi
    };

    // Gözlem yeri ve anı (gök çerçeveli Dünya sahnesi; SkyTelemetry.h).
    struct CaptureSite
    {
        bool set = false;
        double latitudeDeg = 0.0, longitudeDeg = 0.0;   // coğrafi (jeodezik)
        double heightM = 2.0;                          // yerin (elipsoit ya da arazi) üstünde
        double utcJd = 0.0;                            // "utc": "YYYY-MM-DDTHH:MM:SSZ"
        std::string label;
    };

    // Bakış: yerel ufukta azimut/yükseklik ya da bir gök cismi (ad, ör. "Ay").
    struct CaptureLook
    {
        bool set = false;
        double azimuthDeg = 0.0, altitudeDeg = 0.0;
        std::string body;
    };

    struct CaptureShot
    {
        std::string name;
        double time = 0.0;          // s, fizik saati
        double lead = 1.0;          // s: bu kadarı canlı (çizerek) ilerler
        int settleFrames = -1;      // -1: senaryonun değeri
        std::string sensor;         // boş: senaryonun değeri
        CaptureCamera camera;
        CaptureSite site;
        CaptureLook look;
        int thrusterPreview = -1;   // "thrusterPreview": bu gruptaki bütün itici alevleri tam düzeyde (yerleşim denetimi)
        std::string pilotTarget;    // "pilotTarget": pilot hedefi (Tab) bu adlı nesne; "-" hedef yok; boş: değişmez
        int rescue = 0;                  // kurtarma isteği (VehicleCommand::rescue); 0: yok
        std::string mapFocus;       // "mapFocus": harita odağı (varlık adı; "-": yörünge)
        std::string mapCamera;      // "mapCamera": harita kamerası: inertial, orbit, observer (boş: değişmez)
        int mapView = -1;           // "mapView": true harita görünümü (Camera/MapView) açık, false kapalı
        int keyHelp = -1;           // "keyHelp": true tuş düzeni paneli (F1, UI/KeyHelp) açık, false kapalı
        int cockpit = -1;           // "cockpit": true araç içi görünüm (V) açık, false kapalı; -1 değişmez
        int du2Page = -1, du3Page = -1;   // "du2", "du3": kokpit ekran birimi sayfası (UI/PilotHud Du2Page, Du3Page)
    };

    struct CaptureScenario
    {
        std::string name, scene, output, sensor, toneMapper;   // sensor/toneMapper boş: oyuncu ayarı
        uint32_t width = 0, height = 0;
        double step = 0.05;         // s: hızlı ilerletme adımı
        double liveStep = 1.0 / 60.0;   // s: canlı (çizimli) ilerleme adımı
        int settleFrames = 30;
        float exposureStep = 0.5f;
        bool profile = false;   // "profile": true → çekim kaydına GPU/CPU süre dökümü (extras/tools/harita_basarim.py)
        bool hdr = false;
        bool hud = false;           // true: oyun arayüzü (göstergeler) de çekilir; kare arayüz çizildikten sonra alınır
        // Oyuncu ayarlarının yerine (ayar dosyasına yazılmaz): "exposureEv" pozlama dengelemesi (EV), "bloom" açık/kapalı,
        // "glare" göz parlaması. Verilmezse oyuncu ayarı.
        bool hasExposureEv = false;
        double exposureEv = 0.0;
        int bloom = -1, glare = -1, antialiasing = -1;
        std::string clouds;         // "clouds": shell | layered | volumetric (boş: oyuncu ayarı)
        std::string orbitDisplay;   // "orbitDisplay": off | selected | all (boş: oyuncu ayarı)
        std::string displayRange;   // "displayRange": auto | metre basamağı | all (boş: oyuncu ayarı; PlayerSettings::displayRange)
        double continueAt = -1.0;   // s (≥ 0): bu benzetim anında sonraki bölüme kesintisiz geçilir (SceneHandoff)
        // "input": [ { "vk": 32, "from": 4.0, "to": 8.0 } ]: benzetim saatine göre basılı tutulan tuşlar (sanal tuş kodu); oyuncunun
        // girdi yolundan geçer. İlk adımda "basıldı" da bildirilir.
        struct KeyHold { int vk = 0; double from = 0.0, to = 0.0; };
        std::vector<KeyHold> input;
        std::vector<CaptureShot> shots;

        bool Load(const std::string& utf8Path, std::string* error);
        bool FromJson(const Json& j, std::string* error);
    };

    // Oyuncunun (ya da başka bir ana programın) sağladığı işlemler.
    struct CaptureHost
    {
        std::function<double()> simulationTime;
        std::function<void(double dt)> step;                        // bir simülasyon güncellemesi (çizimsiz)
        std::function<void(const CaptureShot&)> applyShot;          // kamera, algılayıcı
        std::function<bool()> streamingIdle;                        // arazi/doku akışı bitti mi
        // Çizilmiş kareyi okur: ldr (ilk satır üstte, [0,1]), hdr (istenirse), telemetri.
        std::function<bool(const CaptureShot&, bool wantHdr, std::vector<float>& ldr, std::vector<float>& hdr, uint32_t& w, uint32_t& h,
            Json& telemetry)> grab;
    };

    class CaptureSession
    {
    public:
        enum class Phase { Idle, FastForward, Live, Settle, Done };

        bool Start(CaptureScenario scenario, const std::string& outputDirectory);
        bool Active() const { return m_phase != Phase::Idle && m_phase != Phase::Done; }
        bool Finished() const { return m_phase == Phase::Done; }
        Phase GetPhase() const { return m_phase; }
        const CaptureScenario& Scenario() const { return m_scenario; }
        const CaptureShot* CurrentShot() const;

        // Yakalama etkinken simülasyonu yalnız oturum ilerletir (host.step): ana program kendi güncellemesini yapmaz.
        struct FrameDirective
        {
            float exposureDt = 0.0f;      // bu karede pozlama uyumuna verilecek süre
            bool grabAfterDraw = false;   // çizimden sonra EndFrame kareyi alır
        };
        // Kare başında (oyun güncellemesi yerine). Hızlı ilerletme işini duvar saati bütçesi kadar burada yapar.
        FrameDirective BeginFrame(CaptureHost& host, double wallBudgetSeconds = 0.05);
        // Çizimden sonra (arayüz çizilmeden önce): gerekiyorsa kareyi alır ve yazar.
        void EndFrame(CaptureHost& host);

        const std::vector<std::string>& Log() const { return m_log; }
        int Failures() const { return m_failures; }

    private:
        void NextShot(CaptureHost& host);

        CaptureScenario m_scenario;
        std::string m_output;
        Phase m_phase = Phase::Idle;
        size_t m_shot = 0;
        int m_settle = 0;
        int m_failures = 0;
        bool m_grabPending = false;
        std::vector<std::string> m_log;
    };

    // VehicleObservation → JSON (yakalama telemetrisi; dış yapay zekâ köprüsü aynı alan adlarını kullanır).
    Json ObservationToJson(const Nebula::VehicleObservation& o);
    // Aracın ayrılmış katları: ad, kütle, araca göre konum (gövde ekseninde: eksenel ve yanal), göreli hız, açısal hız,
    // temas sayısı ve en büyük temas darbesi.
    Json FreeStagesToJson(const Nebula::Scene& scene, const Nebula::Entity& vehicle);
}

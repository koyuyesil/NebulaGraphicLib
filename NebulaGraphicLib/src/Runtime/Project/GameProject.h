#pragma once

// Oyun projesi (game.json): dışa aktarılan programın kimliği, bölüm listesi, başlangıç menüsü teması ve
// varsayılan grafik ayarları. Düzenleyicinin Proje Ayarları penceresi bu dosyayı düzenler; oyuncu programı okur.
//
// Oyuncuya özel, yazılabilir veriler ayrı tutulur (%APPDATA%/<Oyun>):
//   settings.json : PlayerSettings (çözünürlük, backend, ses...)
//   progress.json : GameProgress (tamamlanan bölümler, en iyi süreler, son oynanan)

#include "../Core/Json.h"

#include <string>
#include <vector>

namespace NebulaApp
{
    struct GameLevel
    {
        std::string id;             // kalıcı kimlik (ilerleme kaydı); boşsa sahne dosya adından türetilir
        std::string title;
        std::string description;
        std::string scene;          // içerik köküne göreli .nscene yolu
        bool lockedUntilPrevious = false; // önceki bölüm bitmeden açılmaz
        // Görev dizisi (chapter): aynı chapter'ın bölümleri menüde başlık altında toplanır; "önceki bölüm" aynı chapter
        // içindedir. Boş: chapter'sız (projenin ilk grubu).
        std::string chapter;
        // Görev paketi (Missions/<Görev>/mission.json) ve içindeki bölüm kimliği: tarih, amaç ve görevler oradan okunur.
        std::string mission, missionChapter;
        bool Playable() const { return !scene.empty(); }   // sahnesi olmayan bölüm menüde "hazırlanıyor" görünür
    };

    // Menü metinleri (yerelleştirme ve özelleştirme için).
    struct MenuLabels
    {
        std::string play = "Başla";
        std::string resume = "Devam et";
        std::string levels = "Bölüm seç";
        std::string settings = "Ayarlar";
        std::string about = "Hakkında";
        std::string quit = "Çıkış";
        std::string back = "Geri";
        std::string pauseTitle = "Duraklatıldı";
        std::string restart = "Bölümü yeniden başlat";
        std::string mainMenu = "Ana menü";
    };

    struct MenuTheme
    {
        std::string title;              // boş: proje adı
        std::string subtitle;
        std::string backgroundScene;    // menü arkasında dönen sahne (boş: ilk bölüm)
        float orbitSpeedDeg = 6.0f;     // arka plan kamerasının dönüş hızı (°/s)
        double cameraDistance = 0.0;    // arka plan kamerasının uzaklığı (m; 0: sahneyi kadraja al)
        float cameraPitchDeg = 18.0f;   // arka plan kamerasının eğimi (°)
        bool currentDate = true;        // gök çerçeveli arka planda efemeris tarihi bugün (sistem saati, UTC)
        // Renkler sRGB [r, g, b, a].
        float accent[4] = { 0.24f, 0.55f, 0.99f, 1.0f };
        float panel[4] = { 0.07f, 0.08f, 0.10f, 0.82f };
        float text[4] = { 0.95f, 0.95f, 0.96f, 1.0f };
        float muted[4] = { 0.65f, 0.68f, 0.74f, 1.0f };
        float backdrop[4] = { 0.0f, 0.0f, 0.0f, 0.35f }; // sahnenin üstüne serilen karartma
        int layout = 0;                 // 0: sol sütun, 1: orta
        bool showLevelSelect = true;
        bool showSettings = true;
        bool showAbout = true;
        MenuLabels labels;
    };

    struct PlayerSettings
    {
        uint32_t width = 1280;
        uint32_t height = 720;
        bool fullscreen = false;        // kenarlıksız tam ekran (masaüstü çözünürlüğü)
        std::string backend = "d3d11";  // d3d11 | opengl
        bool vsync = true;
        bool antialiasing = true;       // MSAA (sahne hedefinin örnek sayısı)
        bool bloom = true;
        float exposure = 1.0f;          // pozlama dengelemesi (çarpan; menüde EV olarak)
        std::string sensor = "camera";  // camera | eye (Graphics/PostProcess SensorModel)
        std::string toneMapper = "agx"; // agx | pbrneutral | aces | reinhard
        bool glare = true;              // göz parlaması (Spencer ve ark. 1995; PostProcessChain)
        std::string clouds = "shell";   // bulutlar: shell (ince örtü) | layered (katmanlı, yaklaşık yöntem) | volumetric (hacimsel)
        // Yörünge gösterimi (Orbital/OrbitSelection.h OrbitDisplay): off | selected (yalnız seçili hedef, Tab) | all (tüm
        // gök cisimleri ve işaretli nesneler). Oyuncunun kendi aracının yörüngesi ve tüneller normal görünümde çizilmez.
        std::string orbitDisplay = "selected";
        // Gösterim uzaklığı (Orbital/OrbitSelection RangeSteps; L büyüt / Ş küçült): işaretler, Tab adayları, "tümü" yörüngeleri.
        // "auto" (kamera uzaklığına göre; haritada uzaklaştıkça genişler), metre cinsinden bir basamak ya da "all" (sınırsız).
        std::string displayRange = "auto";
        bool realScaleFov = true;       // görüş açısı ekranın gözde kapladığı açıya eşit (Camera/RealScale)
        float eyeDistanceCm = 60.0f;    // gözün ekrana uzaklığı
        float screenHeightCm = 0.0f;    // ekranın görüntü yüksekliği; 0: ekrandan oku
        float masterVolume = 1.0f;
        float musicVolume = 0.7f;
        float effectsVolume = 0.85f;    // motor, silah, patlama, uyarı ve istasyon sesleri (Audio/SynthAudio)
        float cameraShake = 1.0f;       // kamera sarsıntısı [0, 1] (Combat/CombatFeedback)
        float screenFlash = 0.7f;       // patlama ve hasar parlaması [0, 1]
        float vibration = 1.0f;         // denetleyici titreşimi [0, 1]
        bool cameraEffects = true;      // hızlanmada görüş açısının genişlemesi
        float mouseSensitivity = 1.0f;
        bool invertPitch = false;       // W/S ve sağ çubuk: dikey eksen ters
        bool showFps = false;
        bool developerMode = false;     // betiklere bildirilir: sonsuz yakıt, sınırsız oyun alanı vb.

        Json ToJson() const;
        void FromJson(const Json& j);
    };

    struct GameProject
    {
        static constexpr const char* FileName = "game.json";

        std::string name = "Nebula Oyunu";
        std::string engineVersion;             // projenin yazıldığı motor sürümü (boş: sürüm alanından önceki proje)
        std::string version = "1.0.0";
        std::string developer;
        std::string about;
        std::string scriptsDir = "Scripts";   // dışa aktarmada derlenen betik klasörü
        std::vector<GameLevel> levels;
        MenuTheme menu;
        PlayerSettings defaults;               // oyuncunun ilk açılıştaki ayarları
        // Düzenleyici: son dışa aktarma hedefi. Makineye özeldir, game.json'a yazılmaz (düzenleyicinin kullanıcı ayarında
        // durur: Editor/EditorUserData); eski projelerin "export" alanı yalnız okunur.
        std::string exportDir;
        bool exportZip = false;

        Json ToJson() const;
        void FromJson(const Json& j);
        bool Load(const std::string& path, std::string* error);
        bool Save(const std::string& path, std::string* error) const;

        // Proje sürümü bu motorla çalışır mı (kural: include/NebulaVersion.h). Boş sürüm: eski proje, uyumlu sayılır.
        static bool IsCompatible(const std::string& projectVersion, const std::string& engineVersion);

        std::string DisplayTitle() const { return menu.title.empty() ? name : menu.title; }
        // Pencere başlığı: oyun adı ve yapımcı ("developer", ör. "aerospace.tr | KoyuMavi team").
        std::string WindowTitle() const { return developer.empty() ? DisplayTitle() : DisplayTitle() + " - " + developer; }
        std::string LevelId(size_t index) const;
        // Bir bölüm adı/yolu için tekrar etmeyen kimlik.
        static std::string MakeId(const std::string& text);
    };

    struct LevelProgress
    {
        bool completed = false;
        double bestTime = 0.0;      // saniye (0: kayıt yok)
        int bestScore = 0;
    };

    struct GameProgress
    {
        std::string lastLevel;      // "Devam et" bu bölümü açar
        std::vector<std::pair<std::string, LevelProgress>> levels;

        LevelProgress* Find(const std::string& id);
        const LevelProgress* Find(const std::string& id) const;
        LevelProgress& Get(const std::string& id);
        bool IsUnlocked(const GameProject& project, size_t levelIndex) const;

        bool Load(const std::string& path);
        bool Save(const std::string& path) const;
    };
}

#pragma once

// Tek tıkla oyun dışa aktarma: proje (game.json) + bölüm sahneleri + başvurulan varlıklar + önceden derlenmiş
// betikler + oyuncu programı + MSVC çalışma zamanı DLL'leri tek bir klasöre (isteğe bağlı zip) yazılır.
//
// Çıktı:
//   <hedef>/<Oyun>/<Oyun>.exe          NebulaPlayer.exe kopyası
//   <hedef>/<Oyun>/*.dll               msvcp140, vcruntime140... (uygulama yerel dağıtım; VC++ yeniden dağıtılabilir
//                                      paketi gerekmez — Microsoft "local deployment" yöntemi)
//   <hedef>/<Oyun>/Game/game.json
//   <hedef>/<Oyun>/Game/Scenes/...      bölümler (proje köküne göreli yolları korunur)
//   <hedef>/<Oyun>/Game/Assets/...      modeller (model klasörü: .bin, dokular dahil) ve malzeme dokuları
//   <hedef>/<Oyun>/Game/Missions/...    görev paketleri (mission.json) ve karşılaşma dalgaları
//   <hedef>/<Oyun>/Game/scripts.dll     Scripts/*.cpp'nin Release derlemesi
//
// İş arka plan iş parçacığında yürür; düzenleyici donmaz. Poll sonucu bir kez verir.

#include "../Runtime/Project/GameProject.h"

#include <atomic>
#include <filesystem>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace NebulaApp
{
    struct ExportOptions
    {
        std::string outputDir;          // hedef klasör; oyun bunun içinde <Oyun> alt klasörüne yazılır
        bool compileScripts = true;
        bool makeZip = false;           // <Oyun>.zip de üretilir (Windows tar.exe)
    };

    struct ExportReport
    {
        bool success = false;
        std::string gameDir;            // üretilen oyun klasörü
        std::string exePath;
        std::vector<std::string> log;   // adım adım iletiler
        std::vector<std::string> warnings;
        std::string error;
        size_t fileCount = 0;
        uint64_t totalBytes = 0;
        double seconds = 0.0;
    };

    class GameExporter
    {
    public:
        ~GameExporter();

        // Eşzamanlı dışa aktarma (testler ve komut satırı için). projectRoot: içerik kökü (düzenleyicinin proje klasörü).
        static ExportReport Export(const GameProject& project, const std::filesystem::path& projectRoot, const ExportOptions& options);

        bool Start(const GameProject& project, const std::filesystem::path& projectRoot, const ExportOptions& options);
        bool Busy() const { return m_busy.load(); }
        bool Poll(ExportReport& report);

        // Sahnenin başvurduğu dosyalar (proje köküne göreli ya da mutlak, UTF-8): model dosyaları ve malzeme dokuları.
        static std::vector<std::string> CollectSceneDependencies(const std::string& scenePath, std::string* error);
        // Dışa aktarılacak oyuncu programı: düzenleyicinin yanındaki (öncelik Release) NebulaPlayer.exe.
        static std::filesystem::path FindPlayerExecutable(bool* isDebugBuild = nullptr);
        // Visual Studio'nun yeniden dağıtılabilir CRT klasörü (…\VC\Redist\MSVC\<sürüm>\x64\Microsoft.VC*.CRT).
        static std::filesystem::path FindCrtRedistDirectory();
        // Oyuncu programını ayrı süreç olarak başlatır (düzenleyiciyle aynı yapılandırma öncelikli). Argümanlar UTF-8.
        static bool LaunchPlayer(const std::vector<std::string>& args, std::string* error);

        // Düzenleyicinin yeni bir örneğini başlatır (proje değişimi).
        static bool LaunchEditor(const std::vector<std::string>& args, std::string* error);

    private:
        static bool Launch(const std::filesystem::path& exe, const std::vector<std::string>& args, std::string* error);

        std::thread m_thread;
        std::atomic<bool> m_busy{ false };
        std::mutex m_mutex;
        bool m_ready = false;
        ExportReport m_report;
    };
}

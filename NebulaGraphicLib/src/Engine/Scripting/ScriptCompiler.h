#pragma once

// Betik derleyicisi: Scripts klasöründeki *.cpp dosyalarını makinedeki Visual Studio derleyicisiyle (MSVC cl.exe)
// tek bir DLL'e derler. Visual Studio, Microsoft'un vswhere aracıyla bulunur; derleme ortamı vcvars64.bat ile kurulur.
// Derleme arka plan iş parçacığında çalışır (düzenleyici donmaz). Her derleme benzersiz adlı bir DLL üretir: yüklü
// (kilitli) eski DLL'in üzerine yazılmaz, sıcak yükleme bu sayede mümkündür.
// Komut: cl /std:c++17 /EHsc /LD /MD /O2 /utf-8 /FC /I<SDK> _module.cpp betikler.cpp /Fe<dll>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Nebula
{
    struct CompileMessage
    {
        std::string file;       // tam yol (UTF-8); bağlayıcı hatalarında boş olabilir
        int line = 0;
        int column = 0;
        bool error = true;      // false: uyarı
        std::string code;       // C2065, LNK2019...
        std::string text;
    };

    struct CompileResult
    {
        bool success = false;
        std::string dllPath;
        std::string output;     // derleyicinin tüm çıktısı (UTF-8)
        std::vector<CompileMessage> messages;
        double seconds = 0.0;
        int sourceCount = 0;
    };

    class ScriptCompiler
    {
    public:
        ~ScriptCompiler();

        // Visual Studio C++ araçlarının vcvars64.bat yolu; bulunamazsa boş (error açıklar). Sonuç önbelleğe alınır.
        static std::string FindVcVars(std::string* error);
        // NebulaScript.h'nin bulunduğu klasör: <çalışma klasörü>/include veya <exe>/ScriptSDK.
        static std::string FindSdkInclude();
        // Betik kaynakları (scriptsDir/*.cpp, alfabetik).
        static std::vector<std::string> ListSources(const std::string& scriptsDir);

        // Eşzamanlı derleme (testler ve komut satırı için).
        static CompileResult Compile(const std::string& scriptsDir);
        // Arka planda derleme. Busy() bitene kadar true; Poll sonucu bir kez verir.
        bool Start(const std::string& scriptsDir);
        bool Busy() const { return m_busy.load(); }
        bool Poll(CompileResult& result);
        // Çıktı mesajlarını ayrıştırır (MSVC biçimi: dosya(satır[,sütun]): error C1234: metin).
        static std::vector<CompileMessage> ParseMessages(const std::string& output);

    private:
        std::thread m_thread;
        std::atomic<bool> m_busy{ false };
        std::mutex m_mutex;
        bool m_ready = false;
        CompileResult m_result;
    };
}

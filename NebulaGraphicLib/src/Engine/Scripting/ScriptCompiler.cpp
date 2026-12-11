#include "ScriptCompiler.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <regex>
#include <sstream>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Nebula
{
    namespace fs = std::filesystem;

    namespace
    {
#if defined(_WIN32)
        std::wstring Widen(const std::string& s)
        {
            const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
            std::wstring w(static_cast<size_t>(n > 0 ? n - 1 : 0), L'\0');
            if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
            return w;
        }

        std::string Narrow(const std::wstring& w, UINT codePage = CP_UTF8)
        {
            const int n = WideCharToMultiByte(codePage, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
            std::string s(static_cast<size_t>(n > 0 ? n - 1 : 0), '\0');
            if (n > 1) WideCharToMultiByte(codePage, 0, w.c_str(), -1, s.data(), n, nullptr, nullptr);
            return s;
        }

        bool IsValidUtf8(const std::string& s)
        {
            return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0) > 0 || s.empty();
        }

        // Derleyici konsolsuz çalışınca çıktısı OEM kod sayfasındadır (Türkçe: 857); UTF-8 değilse dönüştürülür.
        std::string ToUtf8(const std::string& bytes)
        {
            if (IsValidUtf8(bytes)) return bytes;
            const int n = MultiByteToWideChar(CP_OEMCP, 0, bytes.data(), static_cast<int>(bytes.size()), nullptr, 0);
            std::wstring w(static_cast<size_t>(n), L'\0');
            MultiByteToWideChar(CP_OEMCP, 0, bytes.data(), static_cast<int>(bytes.size()), w.data(), n);
            return Narrow(w);
        }

        // Toplu iş dosyası OEM kod sayfasında okunur: ASCII dışı yollar için 8.3 kısa yol kullanılır (varsa).
        std::string ShortPath(const std::string& utf8)
        {
            const std::wstring wide = Widen(utf8);
            const DWORD n = GetShortPathNameW(wide.c_str(), nullptr, 0);
            if (n == 0) return utf8;
            std::wstring shortPath(n, L'\0');
            GetShortPathNameW(wide.c_str(), shortPath.data(), n);
            shortPath.resize(wcslen(shortPath.c_str()));
            return Narrow(shortPath, CP_OEMCP);
        }

        // Bir komutu çalıştırır, stdout+stderr'i toplar. Dönen değer çıkış kodu (-1: başlatılamadı).
        int RunProcess(const std::wstring& commandLine, std::string& output)
        {
            SECURITY_ATTRIBUTES sa{ sizeof(sa), nullptr, TRUE };
            HANDLE readPipe = nullptr, writePipe = nullptr;
            if (!CreatePipe(&readPipe, &writePipe, &sa, 0)) return -1;
            SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            si.dwFlags = STARTF_USESTDHANDLES;
            si.hStdOutput = writePipe;
            si.hStdError = writePipe;
            si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
            PROCESS_INFORMATION pi{};
            std::wstring mutableLine = commandLine;
            const BOOL started = CreateProcessW(nullptr, mutableLine.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
            CloseHandle(writePipe);
            if (!started)
            {
                CloseHandle(readPipe);
                return -1;
            }
            char buffer[4096];
            DWORD read = 0;
            while (ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) && read > 0) output.append(buffer, read);
            CloseHandle(readPipe);
            WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            return static_cast<int>(code);
        }

        std::string ExeDirectory()
        {
            wchar_t path[MAX_PATH * 4];
            const DWORD n = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
            if (n == 0) return {};
            return fs::path(std::wstring(path, n)).parent_path().u8string();
        }
#endif
    }

    ScriptCompiler::~ScriptCompiler()
    {
        if (m_thread.joinable()) m_thread.join();
    }

    std::string ScriptCompiler::FindVcVars(std::string* error)
    {
#if defined(_WIN32)
        static std::string cached;
        static bool searched = false;
        static std::string cachedError;
        if (!searched)
        {
            searched = true;
            wchar_t programFiles[MAX_PATH] = L"C:\\Program Files (x86)";
            GetEnvironmentVariableW(L"ProgramFiles(x86)", programFiles, MAX_PATH);
            const fs::path vswhere = fs::path(programFiles) / L"Microsoft Visual Studio" / L"Installer" / L"vswhere.exe";
            std::error_code ec;
            if (!fs::exists(vswhere, ec))
            {
                cachedError = "Visual Studio bulunamadı (vswhere.exe yok). 'C++ ile masaüstü geliştirme' iş yükü gerekli.";
            }
            else
            {
                std::string out;
                const std::wstring cmd = L"\"" + vswhere.wstring() +
                    L"\" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath -utf8";
                RunProcess(cmd, out);
                while (!out.empty() && (out.back() == '\r' || out.back() == '\n' || out.back() == ' ')) out.pop_back();
                const size_t newline = out.find_first_of("\r\n");
                if (newline != std::string::npos) out = out.substr(0, newline);
                const fs::path vcvars = fs::u8path(out) / "VC" / "Auxiliary" / "Build" / "vcvars64.bat";
                if (!out.empty() && fs::exists(vcvars, ec)) cached = vcvars.u8string();
                else cachedError = "Visual Studio C++ araçları (MSVC x64) bulunamadı. Visual Studio Installer'dan "
                                   "'C++ ile masaüstü geliştirme' iş yükünü kurun.";
            }
        }
        if (cached.empty() && error) *error = cachedError;
        return cached;
#else
        if (error) *error = "Betik derleme yalnız Windows'ta (MSVC) destekleniyor.";
        return {};
#endif
    }

    std::string ScriptCompiler::FindSdkInclude()
    {
        std::error_code ec;
        std::vector<fs::path> candidates = { fs::current_path(ec) / "include" };
#if defined(_WIN32)
        const std::string exe = ExeDirectory();
        if (!exe.empty())
        {
            candidates.push_back(fs::u8path(exe) / "ScriptSDK");
            candidates.push_back(fs::u8path(exe) / ".." / ".." / "include"); // x64/Release -> proje klasörü
        }
#endif
        for (const fs::path& c : candidates)
            if (fs::exists(c / "NebulaScript.h", ec)) return fs::weakly_canonical(c, ec).u8string();
        return {};
    }

    std::vector<std::string> ScriptCompiler::ListSources(const std::string& scriptsDir)
    {
        std::vector<std::string> files;
        std::error_code ec;
        for (const auto& entry : fs::directory_iterator(fs::u8path(scriptsDir), ec))
        {
            if (!entry.is_regular_file(ec)) continue;
            std::string ext = entry.path().extension().u8string();
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            if (ext == ".cpp") files.push_back(entry.path().u8string());
        }
        std::sort(files.begin(), files.end());
        return files;
    }

    std::vector<CompileMessage> ScriptCompiler::ParseMessages(const std::string& output)
    {
        std::vector<CompileMessage> messages;
        static const std::regex compilerLine(R"(^\s*(.+?)\((\d+)(?:,(\d+))?\)\s*:\s*(fatal error|error|warning)\s+([A-Za-z]+\d+)\s*:\s*(.*)$)");
        static const std::regex linkerLine(R"(^\s*(.+?)\s*:\s*(fatal error|error|warning)\s+(LNK\d+)\s*:\s*(.*)$)");
        std::istringstream in(output);
        std::string line;
        while (std::getline(in, line))
        {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::smatch m;
            CompileMessage msg;
            if (std::regex_match(line, m, compilerLine))
            {
                msg.file = m[1].str();
                msg.line = std::stoi(m[2].str());
                msg.column = m[3].matched ? std::stoi(m[3].str()) : 0;
                msg.error = m[4].str() != "warning";
                msg.code = m[5].str();
                msg.text = m[6].str();
            }
            else if (std::regex_match(line, m, linkerLine))
            {
                msg.error = m[2].str() != "warning";
                msg.code = m[3].str();
                msg.text = m[4].str();
            }
            else
            {
                continue;
            }
            messages.push_back(std::move(msg));
        }
        return messages;
    }

    CompileResult ScriptCompiler::Compile(const std::string& scriptsDir)
    {
        CompileResult result;
        const auto start = std::chrono::steady_clock::now();
        auto finish = [&](const std::string& message) {
            result.output += message;
            result.messages = ParseMessages(result.output);
            if (!result.success && result.messages.empty()) result.messages.push_back({ {}, 0, 0, true, "", message });
            result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            return result;
        };
#if defined(_WIN32)
        std::string error;
        const std::string vcvars = FindVcVars(&error);
        if (vcvars.empty()) return finish(error);
        const std::string sdk = FindSdkInclude();
        if (sdk.empty()) return finish("NebulaScript.h bulunamadı (çalışma klasöründe include/ veya exe yanında ScriptSDK/ olmalı).");
        std::error_code ec;
        // Derleme, çıktı klasörüne geçilerek yapılır: kaynak yolları mutlak olmalı.
        const fs::path dir = fs::absolute(fs::u8path(scriptsDir), ec).lexically_normal();
        const std::vector<std::string> sources = ListSources(dir.u8string());
        result.sourceCount = static_cast<int>(sources.size());
        if (sources.empty()) return finish("Derlenecek betik yok (" + scriptsDir + "/*.cpp).");

        const fs::path build = dir / ".build";
        fs::create_directories(build, ec);
        {
            std::ofstream module(build / "_module.cpp", std::ios::binary);
            module << "// Otomatik üretildi: betik DLL'inin dışa aktarılan işlevleri.\n#define NEBULA_SCRIPT_MODULE_IMPLEMENTATION\n#include \"NebulaScript.h\"\n";
        }
        const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        const fs::path dll = build / ("NebulaScripts_" + std::to_string(stamp) + ".dll");

        // Eski derleme çıktıları (yüklü olan kilitlidir, silinemez; sorun değil).
        for (const auto& entry : fs::directory_iterator(build, ec))
        {
            const std::string name = entry.path().filename().u8string();
            if (name.rfind("NebulaScripts_", 0) == 0) fs::remove(entry.path(), ec);
        }

        std::ostringstream bat;
        bat << "@echo off\r\n";
        bat << "call \"" << ShortPath(vcvars) << "\" >nul 2>&1\r\n";
        bat << "if errorlevel 1 (echo vcvars64.bat calistirilamadi & exit /b 1)\r\n";
        bat << "cd /d \"" << ShortPath(build.u8string()) << "\"\r\n";
        bat << "cl /nologo /std:c++17 /EHsc /LD /MD /O2 /utf-8 /W3 /FC /I\"" << ShortPath(sdk) << "\" /I\"" << ShortPath(dir.u8string()) << "\" _module.cpp";
        for (const std::string& s : sources) bat << " \"" << ShortPath(s) << "\"";
        bat << " /Fe\"" << dll.filename().u8string() << "\" /link /NOLOGO /INCREMENTAL:NO\r\n";
        bat << "exit /b %errorlevel%\r\n";
        const fs::path batPath = build / "build.bat";
        {
            std::ofstream out(batPath, std::ios::binary);
            out << bat.str();
        }
        std::string raw;
        const int code = RunProcess(L"cmd.exe /d /c \"\"" + batPath.wstring() + L"\"\"", raw);
        result.output = ToUtf8(raw);
        result.success = code == 0 && fs::exists(dll, ec);
        if (result.success) result.dllPath = dll.u8string();
        if (code == -1) return finish("cmd.exe başlatılamadı.");
        return finish(result.success ? "" : "");
#else
        (void)scriptsDir;
        return finish("Betik derleme yalnız Windows'ta (MSVC) destekleniyor.");
#endif
    }

    bool ScriptCompiler::Start(const std::string& scriptsDir)
    {
        if (m_busy.load()) return false;
        if (m_thread.joinable()) m_thread.join();
        m_busy = true;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_ready = false;
        }
        m_thread = std::thread([this, scriptsDir]() {
            CompileResult r = Compile(scriptsDir);
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_result = std::move(r);
                m_ready = true;
            }
            m_busy = false;
        });
        return true;
    }

    bool ScriptCompiler::Poll(CompileResult& result)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_ready) return false;
        m_ready = false;
        result = std::move(m_result);
        return true;
    }
}

#include "GameExporter.h"

#include "../Engine/Core/Utf8Path.h"
#include "../Engine/Scene/SceneSerializer.h"
#include "../Engine/Scripting/ScriptCompiler.h"
#include "../Runtime/Assets/ModelLibrary.h"
#include "../Runtime/Rendering/RockFieldRenderer.h"
#include "../Runtime/Core/Paths.h"

#include <algorithm>
#include <cstdio>
#include <chrono>
#include <fstream>
#include <set>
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

namespace NebulaApp
{
    namespace fs = std::filesystem;

    namespace
    {
        constexpr const char* ExportMarker = ".nebula-export";

        std::string U8(const fs::path& p) { return Nebula::Core::PathToUtf8(p); }
        std::string Generic(const fs::path& p) { const auto s = p.generic_u8string(); return std::string(s.begin(), s.end()); }

        std::string ReadText(const fs::path& p)
        {
            std::ifstream in(p, std::ios::binary);
            std::ostringstream b;
            b << in.rdbuf();
            return b.str();
        }

        bool WriteText(const fs::path& p, const std::string& text)
        {
            std::ofstream out(p, std::ios::binary);
            out << text;
            return static_cast<bool>(out);
        }

        void ReplaceAll(std::string& s, const std::string& from, const std::string& to)
        {
            if (from.empty()) return;
            for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
        }

        // Yol proje kökünün içindeyse köke göreli halini verir; değilse boş.
        std::string RelativeInside(const fs::path& file, const fs::path& root)
        {
            std::error_code ec;
            const fs::path abs = fs::weakly_canonical(file, ec);
            const fs::path base = fs::weakly_canonical(root, ec);
            const fs::path rel = abs.lexically_relative(base);
            if (rel.empty() || *rel.begin() == fs::path("..")) return {};
            return Generic(rel);
        }

#if defined(_WIN32)
        int RunHidden(const std::wstring& commandLine, const fs::path& workingDir)
        {
            STARTUPINFOW si{};
            si.cb = sizeof(si);
            si.dwFlags = STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_HIDE;
            PROCESS_INFORMATION pi{};
            std::wstring cmd = commandLine;
            if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, workingDir.c_str(), &si, &pi)) return -1;
            WaitForSingleObject(pi.hProcess, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(pi.hProcess, &code);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            return static_cast<int>(code);
        }
#endif
    }

    GameExporter::~GameExporter()
    {
        if (m_thread.joinable()) m_thread.join();
    }

    std::vector<std::string> GameExporter::CollectSceneDependencies(const std::string& scenePath, std::string* error)
    {
        std::vector<std::string> out;
        Nebula::Scene scene;
        if (!Nebula::SceneSerializer::Load(scene, scenePath, error)) return out;
        std::set<std::string> seen;
        // "builtin:" ile başlayanlar motorun ürettiği dokulardır (ör. builtin:noise), dosyaları yoktur.
        auto add = [&](const std::string& path) {
            if (!path.empty() && path.rfind("builtin:", 0) != 0 && seen.insert(path).second) out.push_back(path);
        };
        if (scene.environment.stars) add(scene.environment.starCatalog);
        if (scene.environment.stars && !scene.environment.starBackground.empty()) add(scene.environment.starBackground);
        add(scene.environment.encounter);   // karşılaşma dalgaları (Missions/<ad>/dalgalar.json)
        add(scene.environment.ephemeris);   // JPL DE440 kesiti
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (e.collider) add(e.collider->reliefPatch);
            if (e.collider) add(e.collider->reliefMap);   // gök cismi topoğrafyası (16 bit yükseklik haritası)
            if (e.rockField)
                for (const std::string& mesh : e.rockField->meshes)
                    for (int lod = 0; lod < 3; ++lod)
                    {
                        const std::string path = ModelLibrary::PathOf(RockFieldRenderer::LodName(mesh, lod));
                        bool exists = lod == 0;   // uzak düzeyler isteğe bağlı; kök, dosyayı içeren ilk üst klasör
                        std::error_code ec;
                        for (fs::path root = fs::u8path(scenePath).parent_path(); !exists && !root.empty(); root = root.parent_path())
                        {
                            exists = fs::exists(root / fs::u8path(path), ec);
                            if (root == root.parent_path()) break;
                        }
                        if (exists) add(path);
                    }
            if (!e.meshRenderer) continue;
            if (ModelLibrary::IsModelMesh(e.meshRenderer->mesh)) add(ModelLibrary::PathOf(e.meshRenderer->mesh));
            const Nebula::SurfaceMaterial& m = e.meshRenderer->material;
            for (const std::string* map : { &m.baseColorMap, &m.metallicRoughnessMap, &m.normalMap, &m.occlusionMap, &m.emissiveMap, &m.detailMap }) add(*map);
            for (const std::string* folder : { &m.imagery, &m.nightImagery })
            if (!folder->empty())
            {
                // Kademeli görüntü klasörü: bütün paftalar. Göreli yol proje köküne göredir; kök, sahne dosyasının üst
                // klasörlerinden klasörü içeren ilki sayılır.
                std::error_code ec;
                for (fs::path root = fs::u8path(scenePath).parent_path(); !root.empty(); root = root.parent_path())
                {
                    const fs::path dir = root / fs::u8path(*folder);
                    if (fs::is_directory(dir, ec))
                    {
                        for (const fs::directory_entry& f : fs::recursive_directory_iterator(dir, ec))
                            if (f.is_regular_file(ec))
                                add((fs::u8path(*folder) / f.path().lexically_relative(dir)).generic_u8string());
                        break;
                    }
                    if (root == root.parent_path()) break;
                }
            }
        }
        return out;
    }

    fs::path GameExporter::FindPlayerExecutable(bool* isDebugBuild)
    {
        const fs::path exeDir = Paths::ExecutableDirectory();
        std::error_code ec;
        // x64\Debug\NebulaEditor.exe → önce x64\Release\NebulaPlayer.exe (hata ayıklama CRT'si dağıtılamaz).
        const fs::path release = exeDir.parent_path() / "Release" / "NebulaPlayer.exe";
        if (fs::exists(release, ec)) { if (isDebugBuild) *isDebugBuild = false; return release; }
        const fs::path sibling = exeDir / "NebulaPlayer.exe";
        if (fs::exists(sibling, ec))
        {
            if (isDebugBuild) *isDebugBuild = exeDir.filename() == "Debug";
            return sibling;
        }
        return {};
    }

    fs::path GameExporter::FindCrtRedistDirectory()
    {
        std::string error;
        const std::string vcvars = Nebula::ScriptCompiler::FindVcVars(&error);
        if (vcvars.empty()) return {};
        // …\VC\Auxiliary\Build\vcvars64.bat → …\VC\Redist\MSVC\<sürüm>\x64\Microsoft.VC*.CRT
        const fs::path vc = fs::u8path(vcvars).parent_path().parent_path().parent_path();
        const fs::path redist = vc / "Redist" / "MSVC";
        std::error_code ec;
        std::vector<fs::path> versions;
        for (const auto& entry : fs::directory_iterator(redist, ec))
            if (entry.is_directory(ec) && fs::exists(entry.path() / "x64", ec)) versions.push_back(entry.path());
        std::sort(versions.begin(), versions.end(), [](const fs::path& a, const fs::path& b) { return a.filename() > b.filename(); });
        for (const fs::path& v : versions)
            for (const auto& entry : fs::directory_iterator(v / "x64", ec))
            {
                const std::string name = U8(entry.path().filename());
                if (entry.is_directory(ec) && name.rfind("Microsoft.VC", 0) == 0 && name.size() > 4 && name.substr(name.size() - 4) == ".CRT")
                    return entry.path();
            }
        return {};
    }

    bool GameExporter::LaunchPlayer(const std::vector<std::string>& args, std::string* error)
    {
        std::error_code ec;
        fs::path exe = Paths::ExecutableDirectory() / "NebulaPlayer.exe";
        if (!fs::exists(exe, ec)) exe = FindPlayerExecutable();
        if (exe.empty())
        {
            if (error) *error = "NebulaPlayer.exe bulunamadı. Çözümde NebulaPlayer projesini derleyin.";
            return false;
        }
        return Launch(exe, args, error);
    }

    bool GameExporter::LaunchEditor(const std::vector<std::string>& args, std::string* error)
    {
        return Launch(Paths::ExecutableDirectory() / "NebulaEditor.exe", args, error);
    }

    bool GameExporter::Launch(const fs::path& exe, const std::vector<std::string>& args, std::string* error)
    {
#if defined(_WIN32)
        // CommandLineToArgvW kuralına göre tırnaklama (ters eğik çizgiler tırnaktan önce ikilenir).
        auto quote = [](const std::wstring& a) {
            std::wstring q = L"\"";
            size_t slashes = 0;
            for (wchar_t ch : a)
            {
                if (ch == L'\\') { ++slashes; continue; }
                if (ch == L'"') q.append(slashes * 2 + 1, L'\\');
                else q.append(slashes, L'\\');
                slashes = 0;
                q += ch;
            }
            q.append(slashes * 2, L'\\');
            return q + L"\"";
        };
        std::wstring cmd = quote(exe.wstring());
        for (const std::string& a : args) cmd += L" " + quote(fs::u8path(a).wstring());
        STARTUPINFOW si{};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        if (!CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, exe.parent_path().c_str(), &si, &pi))
        {
            if (error) *error = "Program başlatılamadı: " + U8(exe.filename()) + " (hata " + std::to_string(GetLastError()) + ").";
            return false;
        }
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        return true;
#else
        if (error) *error = "Bu platformda desteklenmiyor.";
        return false;
#endif
    }

    ExportReport GameExporter::Export(const GameProject& project, const fs::path& projectRoot, const ExportOptions& options)
    {
        ExportReport report;
        const auto start = std::chrono::steady_clock::now();
        auto fail = [&](const std::string& message) {
            report.error = message;
            report.log.push_back("HATA: " + message);
            report.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
            return report;
        };
        std::error_code ec;

        // ---- Doğrulama ----
        if (project.levels.empty()) return fail("Projede bölüm yok. Proje Ayarları'ndan en az bir sahne ekleyin.");
        if (std::none_of(project.levels.begin(), project.levels.end(), [](const GameLevel& l) { return l.Playable(); }))
            return fail("Projede oynanabilir bölüm yok: hiçbir bölümün sahnesi tanımlı değil.");
        if (options.outputDir.empty()) return fail("Hedef klasör seçilmedi.");
        bool debugPlayer = false;
        const fs::path player = FindPlayerExecutable(&debugPlayer);
        if (player.empty()) return fail("NebulaPlayer.exe bulunamadı. Çözümde NebulaPlayer projesini (Release) derleyin.");
        if (debugPlayer) report.warnings.push_back("Oyuncu programı Debug derlemesi: hata ayıklama CRT'si başka makinelerde bulunmaz. Release derleyin.");

        const std::string gameName = Paths::SanitizeFileName(project.name);
        const fs::path gameDir = fs::u8path(options.outputDir) / fs::u8path(gameName);
        const fs::path contentDir = gameDir / "Game";
        if (fs::exists(gameDir, ec))
        {
            // Yalnız daha önce bu dışa aktarıcının ürettiği klasör silinir (işaret dosyası taşır; yarıda kalan çıktı da).
            if (!fs::exists(gameDir / ExportMarker, ec)) return fail("Hedefte aynı adda başka bir klasör var: " + U8(gameDir));
            fs::remove_all(gameDir, ec);
            if (ec) return fail("Eski çıktı silinemedi (oyun açık olabilir): " + ec.message());
        }
        fs::create_directories(contentDir, ec);
        if (ec) return fail("Klasör oluşturulamadı: " + U8(contentDir) + " (" + ec.message() + ")");
        WriteText(gameDir / ExportMarker, "Nebula dışa aktarma çıktısı. Yeniden dışa aktarmada bu klasör silinip yeniden yazılır.\n");
        report.gameDir = U8(gameDir);
        report.log.push_back("Hedef: " + report.gameDir);

        auto copyFile = [&](const fs::path& from, const fs::path& to) -> bool {
            std::error_code e;
            fs::create_directories(to.parent_path(), e);
            fs::copy_file(from, to, fs::copy_options::overwrite_existing, e);
            if (e) { report.warnings.push_back("Kopyalanamadı: " + U8(from) + " (" + e.message() + ")"); return false; }
            ++report.fileCount;
            report.totalBytes += fs::file_size(to, e);
            return true;
        };

        // ---- Sahneler ve varlıklar ----
        GameProject exported = project;
        exported.exportDir.clear();
        exported.exportZip = false;
        std::set<std::string> copiedAssets;
        std::vector<std::string> scenes;
        // Sahnesi olmayan bölüm ("hazırlanıyor") kopyalanmaz; game.json'da kalır, menüde "hazırlanıyor" görünür.
        for (const GameLevel& l : project.levels)
            if (l.Playable()) scenes.push_back(l.scene);
        const size_t pendingLevels = project.levels.size() - scenes.size();
        if (pendingLevels > 0) report.log.push_back("Hazırlanan (sahnesiz) bölüm: " + std::to_string(pendingLevels) + ", atlandı");
        if (!project.menu.backgroundScene.empty()) scenes.push_back(project.menu.backgroundScene);
        std::set<std::string> doneScenes;
        for (const std::string& sceneRel : scenes)
        {
            if (!doneScenes.insert(sceneRel).second) continue;
            const fs::path src = projectRoot / fs::u8path(sceneRel);
            if (!fs::exists(src, ec)) return fail("Sahne bulunamadı: " + sceneRel);
            std::string error;
            const std::vector<std::string> deps = CollectSceneDependencies(U8(src), &error);
            if (!error.empty()) return fail("Sahne okunamadı: " + sceneRel + " — " + error);

            std::string sceneText = ReadText(src);
            for (const std::string& dep : deps)
            {
                fs::path depPath = fs::u8path(dep);
                if (depPath.is_relative()) depPath = projectRoot / depPath;
                if (!fs::exists(depPath, ec)) { report.warnings.push_back(sceneRel + ": dosya yok, atlandı: " + dep); continue; }
                std::string rel = RelativeInside(depPath, projectRoot);
                if (rel.empty())
                {
                    // Proje dışındaki dosya: Assets/External altına alınır, sahnedeki yol güncellenir.
                    rel = "Assets/External/" + U8(depPath.filename());
                    ReplaceAll(sceneText, dep, rel);
                    ReplaceAll(sceneText, Generic(fs::u8path(dep)), rel);
                }
                const std::string ext = U8(depPath.extension());
                const bool folderModel = ModelLibrary::IsModelMesh("model:" + dep) && (ext == ".gltf" || ext == ".obj" || ext == ".GLTF" || ext == ".OBJ");
                if (folderModel)
                {
                    // glTF (.bin, dokular) ve OBJ (.mtl, dokular) yan dosyalarıyla: model klasörünün tamamı.
                    const fs::path folder = depPath.parent_path();
                    const fs::path targetFolder = contentDir / fs::u8path(rel).parent_path();
                    if (copiedAssets.insert(U8(folder)).second)
                        for (const auto& entry : fs::recursive_directory_iterator(folder, ec))
                            if (entry.is_regular_file(ec)) copyFile(entry.path(), targetFolder / entry.path().lexically_relative(folder));
                }
                else if (copiedAssets.insert(U8(depPath)).second)
                {
                    copyFile(depPath, contentDir / fs::u8path(rel));
                }
            }
            const fs::path dst = contentDir / fs::u8path(sceneRel);
            fs::create_directories(dst.parent_path(), ec);
            if (!WriteText(dst, sceneText)) return fail("Sahne yazılamadı: " + U8(dst));
            ++report.fileCount;
            report.log.push_back("Sahne: " + sceneRel + " (" + std::to_string(deps.size()) + " bağımlılık)");
        }

        // ---- Görev paketleri (zaman çizelgesi, tarih, amaç) ----
        std::set<std::string> missions;
        for (const GameLevel& l : project.levels)
            if (!l.mission.empty()) missions.insert(l.mission);
        for (const std::string& mission : missions)
        {
            const fs::path src = projectRoot / fs::u8path(mission);
            const std::string rel = RelativeInside(src, projectRoot);
            if (rel.empty()) report.warnings.push_back("Görev paketi proje klasörünün dışında, atlandı: " + mission);
            else if (!fs::is_regular_file(src, ec)) report.warnings.push_back("Görev paketi yok, atlandı: " + mission);
            else if (copyFile(src, contentDir / fs::u8path(rel))) report.log.push_back("Görev paketi: " + rel);
        }

        // ---- Betikler ----
        const fs::path scriptsDir = projectRoot / fs::u8path(project.scriptsDir);
        if (options.compileScripts && !Nebula::ScriptCompiler::ListSources(U8(scriptsDir)).empty())
        {
            report.log.push_back("Betikler derleniyor (MSVC, Release)...");
            const Nebula::CompileResult r = Nebula::ScriptCompiler::Compile(U8(scriptsDir));
            if (!r.success)
            {
                std::string first = r.messages.empty() ? r.output : r.messages.front().text;
                return fail("Betikler derlenemedi: " + first);
            }
            if (!copyFile(fs::u8path(r.dllPath), contentDir / "scripts.dll")) return fail("scripts.dll kopyalanamadı.");
            char line[96];
            std::snprintf(line, sizeof(line), "Betikler: %d dosya, %.1f s", r.sourceCount, r.seconds);
            report.log.push_back(line);
        }

        // ---- Proje dosyası ----
        {
            std::string error;
            if (!exported.Save(U8(contentDir / GameProject::FileName), &error)) return fail(error);
            ++report.fileCount;
        }

        // ---- Oyuncu programı ve çalışma zamanı ----
        const fs::path exe = gameDir / fs::u8path(gameName + ".exe");
        if (!copyFile(player, exe)) return fail("Oyuncu programı kopyalanamadı.");
        report.exePath = U8(exe);
        const fs::path crt = FindCrtRedistDirectory();
        if (crt.empty())
            report.warnings.push_back("MSVC çalışma zamanı DLL'leri bulunamadı: hedef makinede Visual C++ yeniden dağıtılabilir paketi gerekebilir.");
        else
        {
            int n = 0;
            for (const auto& entry : fs::directory_iterator(crt, ec))
                if (entry.is_regular_file(ec) && U8(entry.path().extension()) == ".dll" && copyFile(entry.path(), gameDir / entry.path().filename())) ++n;
            report.log.push_back("Çalışma zamanı: " + std::to_string(n) + " DLL (" + U8(crt.filename()) + ")");
        }

        // ---- Zip ----
        if (options.makeZip)
        {
#if defined(_WIN32)
            const fs::path zip = gameDir.parent_path() / fs::u8path(gameName + ".zip");
            fs::remove(zip, ec);
            const std::wstring cmd = L"tar.exe -a -c -f \"" + zip.wstring() + L"\" \"" + gameDir.filename().wstring() + L"\"";
            const int code = RunHidden(cmd, gameDir.parent_path());
            if (code == 0 && fs::exists(zip, ec)) report.log.push_back("Zip: " + U8(zip));
            else report.warnings.push_back("Zip oluşturulamadı (tar.exe çıkış kodu " + std::to_string(code) + ").");
#endif
        }

        report.success = true;
        report.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        char summary[160];
        std::snprintf(summary, sizeof(summary), "Tamamlandı: %zu dosya, %.1f MB, %.1f s", report.fileCount, report.totalBytes / (1024.0 * 1024.0), report.seconds);
        report.log.push_back(summary);
        return report;
    }

    bool GameExporter::Start(const GameProject& project, const fs::path& projectRoot, const ExportOptions& options)
    {
        if (m_busy.load()) return false;
        if (m_thread.joinable()) m_thread.join();
        m_busy = true;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_ready = false;
        }
        m_thread = std::thread([this, project, projectRoot, options]() {
            ExportReport r = Export(project, projectRoot, options);
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_report = std::move(r);
                m_ready = true;
            }
            m_busy = false;
        });
        return true;
    }

    bool GameExporter::Poll(ExportReport& report)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_ready) return false;
        m_ready = false;
        report = std::move(m_report);
        return true;
    }
}

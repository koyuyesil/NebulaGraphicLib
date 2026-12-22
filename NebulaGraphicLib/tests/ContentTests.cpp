// NebulaTests (content): proje içeriği eksiksiz mi? Sahnenin andığı her dosya projede ve göreli yolla durmalı; bölümler ve menü
// var olan sahnelere bakmalı; dışarıdan alınan model yan dosyalarıyla projeye kopyalanmalı; exe'den açılışta proje bulunmalı.
#include "TestRegistry.h"
#include "Editor/GameExporter.h"
#include "Editor/ProjectAssets.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Runtime/Core/Paths.h"
#include "Runtime/Project/GameProject.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

namespace fs = std::filesystem;

namespace
{
    using namespace NebulaApp;
    int failures = 0;
    void Check(bool ok, const std::string& what)
    {
        if (!ok) { std::printf("  HATA: %s\n", what.c_str()); ++failures; }
    }
    void Write(const fs::path& p, const std::string& text)
    {
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << text;
    }

    int Run(int, char** argv)
    {
        failures = 0;
        const fs::path root = fs::u8path(argv[1]);
        std::error_code ec;

        size_t files = 0;
        const std::vector<std::string> scenes = ProjectAssets::SceneFiles(root);
        for (const std::string& scene : scenes)
        {
            std::string error;
            Nebula::Scene loaded;
            Check(Nebula::SceneSerializer::Load(loaded, (root / fs::u8path(scene)).u8string(), &error), scene + " okunur: " + error);
            for (const std::string& dep : GameExporter::CollectSceneDependencies((root / fs::u8path(scene)).u8string(), &error))
            {
                const fs::path p = fs::u8path(dep);
                ++files;
                Check(p.is_relative() && *p.lexically_normal().begin() != fs::path(".."), scene + ": proje dışı yol: " + dep);
                Check(fs::exists(root / p, ec), scene + ": dosya yok: " + dep);
            }
        }
        std::printf("  %zu sahne, %zu dosya başvurusu\n", scenes.size(), files);
        Check(!scenes.empty(), "projede sahne var");

        GameProject project;
        std::string error;
        Check(project.Load((root / GameProject::FileName).u8string(), &error), "game.json: " + error);
        for (const GameLevel& level : project.levels)
            if (level.Playable()) Check(fs::exists(root / fs::u8path(level.scene), ec), level.title + ": sahne yok: " + level.scene);
        Check(project.menu.backgroundScene.empty() || fs::exists(root / fs::u8path(project.menu.backgroundScene), ec), "menü sahnesi");

        // Dışarıdaki model yan dosyalarıyla projeye alınır.
        const fs::path temp = fs::temp_directory_path() / "NebulaTests_content";
        fs::remove_all(temp, ec);
        const fs::path out = temp / fs::u8path(u8"indirilen dosyalar ğş"), game = temp / "oyun";
        fs::create_directories(game);
        Write(out / "kutu.gltf", "{\"buffers\":[{\"uri\":\"kutu%20veri.bin\"}],\"images\":[{\"uri\":\"doku/renk.png\"},{\"uri\":\"data:image/png;base64,AA\"},{\"uri\":\"yok.png\"}]}");
        Write(out / "kutu veri.bin", "bin");
        Write(out / "doku/renk.png", "png");
        Write(out / "ilgisiz.txt", "x");
        Write(out / "tas.obj", "mtllib tas.mtl\r\nv 0 0 0\r\n");
        Write(out / "tas.mtl", "newmtl a\r\nmap_Kd -s 1 1 1 tas_renk.png\r\nmap_Bump doku/renk.png\r\n");
        Write(out / "tas_renk.png", "tas");
        std::vector<std::string> missing;
        const std::string kutu = ProjectAssets::AdoptModel((out / "kutu.gltf").u8string(), game, &missing, &error);
        Check(kutu == "Assets/Models/kutu/kutu.gltf", "glTF yolu: " + kutu + " " + error);
        Check(fs::exists(game / "Assets/Models/kutu/kutu veri.bin") && fs::exists(game / "Assets/Models/kutu/doku/renk.png"), "glTF yan dosyaları");
        Check(!fs::exists(game / "Assets/Models/kutu/ilgisiz.txt"), "ilgisiz dosya kopyalanmaz");
        Check(missing.size() == 1 && missing[0] == "yok.png", "eksik dosya bildirilir");
        missing.clear();
        const std::string tas = ProjectAssets::AdoptModel((out / "tas.obj").u8string(), game, &missing, &error);
        Check(tas == "Assets/Models/tas/tas.obj" && missing.empty() && fs::exists(game / "Assets/Models/tas/tas_renk.png") && fs::exists(game / "Assets/Models/tas/doku/renk.png"), "OBJ + MTL + dokular");
        Check(ProjectAssets::AdoptModel((game / fs::u8path(kutu)).u8string(), game, nullptr, &error) == kutu, "projedeki model yerinde kalır");
        Check(ProjectAssets::AdoptModel((out / "kutu.gltf").u8string(), game, nullptr, &error) == kutu, "aynı model ikinci kez kopyalanmaz");
        Write(out / "b/kutu.gltf", "{}");
        Check(ProjectAssets::AdoptModel((out / "b/kutu.gltf").u8string(), game, nullptr, &error) == "Assets/Models/kutu_2/kutu.gltf", "aynı adlı başka model üzerine yazmaz");

        // Exe'den açılış: kaynak duruyorsa projenin aslı, yoksa çıktıdaki kopya.
        const fs::path exe = temp / "cikti", source = temp / fs::u8path(u8"proje aslı");
        Check(Paths::FindEditorProject(exe, GameProject::FileName).empty(), "içerik yoksa boş");
        Write(exe / "Game/game.json", "{}");
        Write(source / "game.json", "{}");
        Write(exe / "Game/.nebula-kaynak", "\xEF\xBB\xBF" + source.u8string() + "\r\n");
        Check(Paths::FindEditorProject(exe, GameProject::FileName) == source, "kaynak proje açılır");
        fs::remove(source / "game.json");
        Check(Paths::FindEditorProject(exe, GameProject::FileName) == exe / "Game", "kaynak yoksa çıktıdaki kopya");
        fs::remove_all(temp, ec);

        std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
        return failures ? 1 : 0;
    }
}

NEBULA_TEST(content, "Proje içeriği: sahnelerin bütün dosyaları projede, model içe aktarma, exe'den açılış", Run, false)

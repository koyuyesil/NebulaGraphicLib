#pragma once

// Oyun projesi üretimi. Her oyun, motorun sürümlenmiş SDK'sına bağlanan kendi Visual Studio çözümüdür:
//
//   <Ad>/<Ad>.sln            Visual Studio ile açılır, F5 ile çalışır
//   <Ad>/game.json           düzenleyicinin açtığı proje dosyası + engineVersion
//   <Ad>/Nebula.props        SDK'nın bulunması (Nebula.local.props: makineye özel yol, git dışında)
//   <Ad>/Source/             Game.vcxproj, main.cpp (tek çağrı: Nebula::RunGame)
//   <Ad>/Scripts/            Scripts.vcxproj → scripts.dll (oyun kuralları)
//   <Ad>/Scenes, Missions, Objects, Assets
//   <Ad>/NebulaSDK/          yalnız "VS projesi olarak ver" ile: gömülü SDK kopyası
//
// Visual Studio dosyaları sdk/templates/VisualStudio altındaki şablondan yazılır; {{AD}} biçimli alanlar doldurulur.

#include "../Runtime/Project/GameProject.h"

#include <filesystem>
#include <string>
#include <vector>

namespace NebulaApp
{
    struct ProjectTemplate
    {
        const char* id;
        const char* name;
        const char* description;
    };

    struct ProjectResult
    {
        bool success = false;
        std::string error;
        std::filesystem::path root;       // proje klasörü
        std::filesystem::path solution;   // .sln
        std::vector<std::string> warnings;
    };

    class ProjectGenerator
    {
    public:
        static const std::vector<ProjectTemplate>& Templates();

        // Yeni proje: <parent>/<ad>. Klasör varsa ve boş değilse dokunulmaz, hata döner.
        static ProjectResult Create(const std::string& name, const std::filesystem::path& parent, const std::string& templateId);

        // Var olan projeye eksik Visual Studio dosyalarını ekler; var olan dosyaların üzerine yazmaz.
        static ProjectResult AddVisualStudioFiles(const std::filesystem::path& root);

        // "VS projesi olarak ver": projenin kopyası + içine gömülü SDK. Hedef <outputDir>/<proje klasörü adı>_VS.
        // Alan kişi yalnız Visual Studio ile derler; düzenleyici ya da kurulu SDK gerekmez.
        static ProjectResult ExportVisualStudio(const std::filesystem::path& root, const std::filesystem::path& outputDir);

        // Projenin çözümü (kök klasördeki ilk .sln); yoksa boş.
        static std::filesystem::path FindSolution(const std::filesystem::path& root);
        // SDK kaynak dosyaları (şablonlar, NebulaSDK.props): kaynak ağacında sdk/, pakette exe'nin üst klasörü.
        static std::filesystem::path FindSdkFiles();
        // Derlenmiş kütüphaneleri de içeren paket: NEBULA_SDK, düzenleyicinin paketi, <repo>/x64/NebulaSDK/<sürüm>,
        // %LOCALAPPDATA%/NebulaSDK/<ana.alt>. Yoksa boş.
        static std::filesystem::path FindSdkPackage();
        // Derleme (Nebula.props) SDK'yı kendi arama sırasıyla bulamıyorsa Nebula.local.props'a paketin yolunu yazar.
        // Elle yazılmış Nebula.local.props'a dokunmaz; paket yoksa bir şey yapmaz (derleme NEBULA001 verir).
        static bool EnsureSdkPath(const std::filesystem::path& root, std::string* error = nullptr);
        // Dosya, klasör ve exe adı: boşluklar ve dosya adında geçersiz karakterler atılır (Türkçe harfler kalır).
        static std::string FileNameOf(const std::string& projectName);
    };
}

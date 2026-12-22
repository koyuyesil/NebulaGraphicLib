#pragma once
// Motor testleri: her dosya kendi testini NEBULA_TEST ile kaydeder, NebulaTests.exe hepsini ya da adıyla birini çalıştırır.
// Test işlevi bir program girişi gibi davranır: argv[0] test adı, argv[1] içerik kökü (Oyunlar/AyGorevi klasörü),
// sonrası komut satırından gelen ek bağımsız değişkenler. Dönüş 0: başarılı. Çalışma klasörü içerik köküdür.

#include <filesystem>
#include <vector>

namespace NebulaTests
{
    // Motor kaynağının kökü (NebulaGraphicLib klasörü; --engine). TestMain doldurur.
    inline std::filesystem::path& EngineRoot()
    {
        static std::filesystem::path root;
        return root;
    }

    using TestFunction = int (*)(int argc, char** argv);

    struct TestInfo
    {
        const char* name;
        const char* description;
        TestFunction run;
        bool slow;   // uzun süren (dakikalar) ya da GPU/Visual Studio gerektiren: "hızlı" kümede atlanır
    };

    inline std::vector<TestInfo>& Registry()
    {
        static std::vector<TestInfo> tests;
        return tests;
    }

    struct Registrar
    {
        Registrar(const char* name, const char* description, TestFunction run, bool slow)
        {
            Registry().push_back({ name, description, run, slow });
        }
    };
}

#define NEBULA_TEST(id, description, function, slow) \
    static const NebulaTests::Registrar g_nebulaTest_##id(#id, description, function, slow);

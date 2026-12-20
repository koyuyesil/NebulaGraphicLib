#pragma once
// Motor testleri: her dosya kendi testini NEBULA_TEST ile kaydeder, NebulaTests.exe hepsini ya da adıyla birini çalıştırır.
// Test işlevi bir program girişi gibi davranır: argv[0] test adı, argv[1] içerik kökü (NebulaGraphicLib klasörü),
// sonrası komut satırından gelen ek bağımsız değişkenler. Dönüş 0: başarılı. Çalışma klasörü içerik köküdür.

#include <vector>

namespace NebulaTests
{
    using TestFunction = int (*)(int argc, char** argv);

    struct TestInfo
    {
        const char* name;
        const char* description;
        TestFunction run;
        bool slow;   // uzun süren (dakikalar) ya da GPU/Visual Studio gerektiren: "hızlı" kümede atlanır
        bool legacy = false;   // plansız eski bölümler (önemsiz): yalnız "legacy" ya da adıyla çalışır, silinmez
    };

    inline std::vector<TestInfo>& Registry()
    {
        static std::vector<TestInfo> tests;
        return tests;
    }

    struct Registrar
    {
        Registrar(const char* name, const char* description, TestFunction run, bool slow, bool legacy = false)
        {
            Registry().push_back({ name, description, run, slow, legacy });
        }
    };
}

#define NEBULA_TEST(id, description, function, slow) \
    static const NebulaTests::Registrar g_nebulaTest_##id(#id, description, function, slow);
// Plansız eski bölümlerin testleri (Ay Görevi, ISS↔Ay, Orion bölümleri): öncelik üç görev dizisinde (Artemis II, Crew-1,
// Apollo 17) ve test senaryolarında. Varsayılan ve "all" kümelerinde atlanır; "NebulaTests legacy" ile çalışır.
#define NEBULA_TEST_LEGACY(id, description, function, slow) \
    static const NebulaTests::Registrar g_nebulaTest_##id(#id, description, function, slow, true);

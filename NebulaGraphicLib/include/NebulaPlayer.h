#pragma once

// Nebula oynatıcı kütüphanesi (NebulaPlayerLib): pencere, başlangıç menüsü, bölüm geçişi, ayarlar, kayıt ve oyun döngüsü.
// Oyunun kendi main.cpp dosyası yalnız RunGame'i çağırır:
//
//     #include "NebulaPlayer.h"
//     NEBULA_PREFER_DISCRETE_GPU()
//     int main(int argc, char** argv) { return Nebula::RunGame(argc, argv); }
//
// İçerik kökü (game.json'ın klasörü) sırayla aranır: --content, GameLaunch::contentRoot, <exe>/Game, <exe>, exe'nin üst
// klasörleri (en çok 4 düzey; Visual Studio'da F5 ile bin/x64/Release/Oyun.exe proje klasörünü böyle bulur).
// Betikler: --scripts, <içerik kökü>/scripts.dll, <exe>/scripts.dll.

namespace Nebula
{
    struct GameLaunch
    {
        const char* contentRoot = nullptr;   // UTF-8; nullptr: yukarıdaki sırayla aranır
    };

    // Oyunu çalıştırır, pencere kapanınca döner. Dönüş: süreç çıkış kodu (0: başarılı).
    int RunGame(int argc, char** argv, const GameLaunch& launch = {});
}

// Çift GPU'lu dizüstülerde (NVIDIA Optimus / AMD PowerXpress) sürücüden yüksek performanslı GPU'yu ister. Sürücü bu
// simgeleri yalnız exe'nin dışa aktarma tablosunda arar; kütüphanede olamaz, exe'nin main.cpp dosyasına bir kez yazılır.
#if defined(_WIN32)
#define NEBULA_PREFER_DISCRETE_GPU() \
    extern "C" { __declspec(dllexport) unsigned long NvOptimusEnablement = 0x00000001; \
                 __declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1; }
#else
#define NEBULA_PREFER_DISCRETE_GPU()
#endif

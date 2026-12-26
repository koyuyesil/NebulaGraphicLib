#pragma once

// İnsan girdi eşlemesi: klavye ve gamepad → VehicleCommand (ControlSource::Human). Tuşlar sabit tuş düzeninden
// (Engine/Control/KeyLayout; fiziksel tuş, klavye dilinden bağımsız); burada tuş kodu yazılmaz.
//   Gamepad: sağ tetik gaz, A tam itki, sol çubuk öteleme, sağ çubuk pitch/roll, LB/RB yaw, Y SAS, X ateş / kademe, B silah
// Hedef, yönelim kipleri, plan ve otonom yaklaşma PilotAssist::HandleInput'tadır; zaman hızlandırma SceneRuntime'dadır.

#include "../../Engine/Control/VehicleControl.h"
#include "../../Engine/Scripting/ScriptSystem.h"

namespace NebulaApp
{
    class VehicleInputMap
    {
    public:
        static constexpr float ThrottleRate = 0.6f;   // 1/s
        float throttleSetting = 0.0f;

        bool invertPitch = false;      // ayar: W/S (ve sağ çubuk) dikey ekseni ters
        void Reset() { throttleSetting = 0.0f; }
        // Pilotun gördüğü eksenler (gövde): ileri F, yukarı U; sağ S = F × U. Kamera aracın arkasındayken tuşların yönü ekranla
        // aynı olur. Varsayılan (F = −Z, U = +Y) eski eşlemedir. steer: A/D dönüş (sapma), Q/E yatış (savaş aracı).
        struct Frame { float forward[3] = { 0, 0, -1 }, up[3] = { 0, 1, 0 }; bool steer = false; };
        // currentMode: pilot yardımcısının kipi (gamepad Y düğmesi SAS'ı açıp kapatır).
        // fine: aracın şu anki kumanda ölçeği (Caps Lock değiştirir).
        // armed: araç silah taşıyor (ateş tuşu ateş eder); değilse ateş tuşu kademe ayırır.
        // hasMainEngine: ileri itki ana motoru yakar; yoksa ileri öteleme yapar.
        Nebula::VehicleCommand Read(const Nebula::ScriptInputState& keys, float dt, int currentMode, bool fine = false, bool armed = false,
            bool hasMainEngine = true, const Frame* frame = nullptr);
        // Pilot kaptan koltuğunda değil: uçuş tuşları aracı sürmez. Ayaktaysa W/S/A/D (sol çubuk) başın baktığı yöne göre yürür.
        // headYawDeg: başın kabin çerçevesindeki sapması (+ sola).
        // console: büyük ekrandaki oyunun koltuğunda oturuyor (CabinWalk::AtConsole).
        static Nebula::VehicleCommand ReadCabin(const Nebula::ScriptInputState& keys, float headYawDeg, bool console = false);
        // Her kipte geçerli kabin istekleri (kalk / otur, ışık).
        static void ReadCabinRequests(const Nebula::ScriptInputState& keys, Nebula::VehicleCommand& command);
    };
}

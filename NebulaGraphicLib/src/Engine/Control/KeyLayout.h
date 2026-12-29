#pragma once

// Oyun tuş düzeni (sabit): her eylem klavyedeki FİZİKSEL tuşa bağlıdır. Tuş, PC klavyesi tarama kodu (scan code, küme 1;
// 0xE0 önekli genişletilmiş tuşlar 0xE0xx) ile saklanır; klavye dili ne olursa olsun aynı yerdeki tuştur (ör. P'nin
// sağındaki tuş 0x1A: TR-Q'da "Ğ", ABD'de "[", Almanca'da "Ü"). Çalışırken o anki düzende sanal tuşa çevrilir
// (Windows MapVirtualKeyExW, MAPVK_VSC_TO_VK_EX) ve ekranda tuşun o dildeki adı gösterilir (GetKeyNameTextW).
// Kaynak: Microsoft, "Keyboard Input Overview — Scan codes" ve USB HID / PS/2 küme 1 tarama kodu tablosu.
//
// Betik ve senaryo tuş yazmaz: insan girdisi VehicleInputMap → VehicleCommand (ControlChannel) yolundan geçer.

#include <string>

namespace Nebula
{
    struct ScriptInputState;

    enum class GameAction : int
    {
        // Uçuş (gövde ekseni)
        NoseDown, NoseUp, RollLeft, RollRight, YawLeft, YawRight,
        Forward, Reverse,                       // ileri itki (ana motor; yoksa öteleme) · ters itici (geri öteleme)
        TranslateUp, TranslateDown, TranslateLeft, TranslateRight,
        FineControl,
        // Gaz
        ThrottleUp, ThrottleDown, ThrottleFull, ThrottleCut,
        // Eylem
        Fire,                                   // silahlı araçta ateş, silahsız araçta kademe ayır
        CycleWeapon, PreviousWeapon, AimAssist, FlightAssist,
        Absorber, Flare, Smoke, Jammer,          // savunma yetenekleri (AbilityKind sırası)
        Hangar,                                  // yükseltme ekranı
        // Hedef ve pilot yardımcısı
        NextTarget, PreviousTarget, ClearTarget,
        Sas, AttitudeModes,                     // AttitudeModes: 1–0 rakam sırası (DigitKey)
        ManeuverAssist, AssistOff, Rendezvous,
        // Kamera ve görünüm
        CameraFree, Cockpit,
        CabinUse, CabinLights, CabinView,       // araç içinde kalk / otur, ışık kipi, pilotun arkasından bakış
        KeyHelp, HideHud, Map, MapFocusNext, MapFocusPrevious, MapCamera, SkyMap, WarpSlower, WarpFaster, Pause, RangeDown, RangeUp, Menu,
        Count
    };

    namespace KeyLayout
    {
        constexpr int MaxKeys = 2;
        struct Binding
        {
            GameAction action;
            int keys[MaxKeys];       // fiziksel tarama kodları (0: yok)
            const char* group;       // ayarlar ve F1 paneli başlığı
            const char* text;        // görev
        };
        const Binding& Get(GameAction a);
        int Count();                 // = GameAction::Count
        const Binding& At(int i);

        // Rakam sırası 1–0 (AttitudeModes): d = 0..9 → '0'..'9' tuşunun tarama kodu.
        int DigitKey(int digit);

        // Fiziksel tuş → o anki klavye düzeninde sanal tuş (ScriptInputState indeksi); 0: karşılığı yok.
        int VirtualKey(int scanCode);
        // Tuşun o anki klavye dilindeki adı (UTF-8), ör. "Ğ" ya da "[".
        std::string KeyName(int scanCode);
        // Eylemin tuşları, "A / B" biçiminde.
        std::string KeysText(GameAction a);

        bool Down(const ScriptInputState& s, GameAction a);
        bool Pressed(const ScriptInputState& s, GameAction a);
        bool DigitPressed(const ScriptInputState& s, int digit);
        // Testler ve kayıt oynatma: eylemin ilk tuşunu basılı (pressed: bu karede basıldı) yapar.
        void Press(ScriptInputState& s, GameAction a, bool pressedThisFrame = true);
    }
}

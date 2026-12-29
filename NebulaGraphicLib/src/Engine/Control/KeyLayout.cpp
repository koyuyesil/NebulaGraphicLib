#include "KeyLayout.h"

#include "../Scripting/ScriptSystem.h"

#if defined(_WIN32)
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace Nebula
{
    namespace KeyLayout
    {
        namespace
        {
            using A = GameAction;
            // Tarama kodları (küme 1). Konum adları TR-Q / ABD düzenine göre yorumdadır.
            constexpr int Esc = 0x01, Tab = 0x0F, Q = 0x10, W = 0x11, E = 0x12, R = 0x13, T = 0x14, O = 0x18, P = 0x19,
                Y = 0x15, U = 0x16, H = 0x23, J = 0x24, K = 0x25, L = 0x26, Z = 0x2C, X = 0x2D, B = 0x30, N = 0x31, OemBracketL = 0x1A /* Ğ / [ */, OemBracketR = 0x1B /* Ü / ] */, LCtrl = 0x1D, ASc = 0x1E, S = 0x1F, D = 0x20, F = 0x21, G = 0x22,
                OemSemicolon = 0x27 /* Ş / ; */, OemQuote = 0x28 /* İ / ' */, LShift = 0x2A, C = 0x2E, V = 0x2F,
                RShift = 0x36, NumMul = 0x37, Space = 0x39, Caps = 0x3A, F1 = 0x3B, F2 = 0x3C, F3 = 0x3D, F4 = 0x3E, F5 = 0x3F,
                F6 = 0x40, F7 = 0x41, F8 = 0x42, F9 = 0x43, NumSub = 0x4A, NumAdd = 0x4E,
                NumDiv = 0xE035, RCtrl = 0xE01D, ArrowUp = 0xE048, ArrowLeft = 0xE04B, ArrowRight = 0xE04D, ArrowDown = 0xE050, Home = 0xE047, End = 0xE04F, PageUp = 0xE049, PageDown = 0xE051, Del = 0xE053;

            const Binding Table[] = {
                { A::NoseDown, { W, 0 }, "Uçuş", "Burun aşağı (yunuslama)" },
                { A::NoseUp, { S, 0 }, "Uçuş", "Burun yukarı (yunuslama)" },
                { A::RollLeft, { ASc, 0 }, "Uçuş", "Sola yatış (savaş aracında sola dönüş)" },
                { A::RollRight, { D, 0 }, "Uçuş", "Sağa yatış (savaş aracında sağa dönüş)" },
                { A::YawLeft, { Q, 0 }, "Uçuş", "Sola sapma (savaş aracında sola yatış)" },
                { A::YawRight, { E, 0 }, "Uçuş", "Sağa sapma (savaş aracında sağa yatış)" },
                { A::Forward, { LShift, RShift }, "Uçuş", "İleri itki (basılı): ana motor tam itki; ana motoru olmayan araçta ileri öteleme" },
                { A::Reverse, { LCtrl, RCtrl }, "Uçuş", "Ters itici (basılı): geri öteleme, yavaşlama" },
                { A::TranslateUp, { ArrowUp, 0 }, "Uçuş", "Yukarı öteleme" },
                { A::TranslateDown, { ArrowDown, 0 }, "Uçuş", "Aşağı öteleme" },
                { A::TranslateLeft, { ArrowLeft, 0 }, "Uçuş", "Sola öteleme" },
                { A::TranslateRight, { ArrowRight, 0 }, "Uçuş", "Sağa öteleme" },
                { A::FineControl, { Caps, 0 }, "Uçuş", "Hassas / kaba kumanda" },
                { A::ThrottleUp, { NumAdd, OemSemicolon }, "Gaz", "Gaz artır (basılı)" },
                { A::ThrottleDown, { NumSub, OemQuote }, "Gaz", "Gaz azalt (basılı)" },
                { A::ThrottleFull, { NumMul, OemBracketL }, "Gaz", "Tam gaz" },
                { A::ThrottleCut, { NumDiv, OemBracketR }, "Gaz", "Gazı kes" },
                { A::Fire, { Space, 0 }, "Eylem", "Ateş (silahlı araç, basılı) · kademe ayır (silahsız araç)" },
                { A::CycleWeapon, { Tab, 0 }, "Eylem", "Sonraki silah" },
                { A::PreviousWeapon, { Y, 0 }, "Eylem", "Önceki silah" },
                { A::AimAssist, { T, 0 }, "Eylem", "Nişan yardımı aç / kapat" },
                { A::FlightAssist, { H, 0 }, "Eylem", "Uçuş yardımı aç / kapat (bırakınca istasyona göre hızı sönümler)" },
                { A::Absorber, { Z, 0 }, "Savunma", "Hasar emici alan" },
                { A::Flare, { X, 0 }, "Savunma", "Flare: güdümlü mermileri yanıltır" },
                { A::Smoke, { B, 0 }, "Savunma", "Sis perdesi: düşman nişanını keser" },
                { A::Jammer, { J, 0 }, "Savunma", "Karıştırıcı: çevredeki düşmanların nişanını bozar" },
                { A::Hangar, { U, 0 }, "Eylem", "Hangar: silah, kalkan ve drone yükseltmeleri" },
                { A::NextTarget, { F, 0 }, "Hedef", "Sonraki hedef" },
                { A::PreviousTarget, { R, 0 }, "Hedef", "Önceki hedef" },
                { A::ClearTarget, { Del, 0 }, "Hedef", "Hedefi bırak" },
                { A::Sas, { G, 0 }, "Pilot yardımı", "SAS (yönelim tutma) aç / kapat" },
                { A::AttitudeModes, { 0x02, 0x0B }, "Pilot yardımı", "Yönelim kipleri: 1/2 ileri/geri · 3/4 normal · 5/6 radyal · 7/8 hedef · 9 göreli · 0 manevra" },
                { A::ManeuverAssist, { P, 0 }, "Pilot yardımı", "Manevra yardımı ve plan" },
                { A::AssistOff, { End, 0 }, "Pilot yardımı", "Manevra yardımını kapat, planı sil" },
                { A::Rendezvous, { O, 0 }, "Pilot yardımı", "Otonom yanaşma" },
                { A::CameraFree, { C, 0 }, "Kamera", "Serbest / takip kamerası" },
                { A::Cockpit, { V, 0 }, "Kamera", "Kokpit görünümü" },
                { A::CabinUse, { K, 0 }, "Kabin", "Koltuktan kalk / otur (kokpit görünümünde; ayaktayken W A S D yürür, Q E döner)" },
                { A::CabinLights, { L, 0 }, "Kabin", "Kabin ışığı: RGB, neon, çalışma, kapalı" },
                { A::CabinView, { N, 0 }, "Kabin", "Kabinde pilotun arkasından bakış aç / kapat" },
                { A::KeyHelp, { F1, 0 }, "Görünüm", "Tuş düzeni" },
                { A::HideHud, { F2, 0 }, "Görünüm", "Arayüzü gizle" },
                { A::Map, { F3, 0 }, "Görünüm", "Harita" },
                { A::MapFocusNext, { PageDown, 0 }, "Görünüm", "Haritada sonraki odak: gök cisimleri, araç, hedef" },
                { A::MapFocusPrevious, { PageUp, 0 }, "Görünüm", "Haritada önceki odak" },
                { A::MapCamera, { Home, 0 }, "Görünüm", "Harita kamerası: yıldızlara sabit, yörüngeyle dönen, dışarıdan izleyen" },
                { A::SkyMap, { F4, 0 }, "Görünüm", "Gök haritası" },
                { A::WarpSlower, { F5, 0 }, "Zaman", "Zamanı yavaşlat" },
                { A::WarpFaster, { F6, 0 }, "Zaman", "Zamanı hızlandır" },
                { A::Pause, { F7, 0 }, "Zaman", "Duraklat / devam" },
                { A::RangeDown, { F8, 0 }, "Görünüm", "Gösterim uzaklığı küçült" },
                { A::RangeUp, { F9, 0 }, "Görünüm", "Gösterim uzaklığı büyüt" },
                { A::Menu, { Esc, 0 }, "Görünüm", "Menü" },
            };
            static_assert(sizeof(Table) / sizeof(Table[0]) == static_cast<size_t>(GameAction::Count), "her eylemin bir satırı olmalı");

            // ABD düzeni karşılıkları (Windows dışı ya da çeviri yoksa).
            int FallbackVk(int sc)
            {
                switch (sc)
                {
                case Esc: return 0x1B; case Tab: return 0x09; case Space: return 0x20; case Caps: return 0x14;
                case LShift: return 0xA0; case RShift: return 0xA1; case LCtrl: return 0xA2; case RCtrl: return 0xA3;
                case OemBracketL: return 0xDB; case OemBracketR: return 0xDD; case OemSemicolon: return 0xBA; case OemQuote: return 0xDE;
                case NumMul: return 0x6A; case NumAdd: return 0x6B; case NumSub: return 0x6D; case NumDiv: return 0x6F;
                case ArrowUp: return 0x26; case ArrowDown: return 0x28; case ArrowLeft: return 0x25; case ArrowRight: return 0x27; case Home: return 0x24; case End: return 0x23; case PageUp: return 0x21; case PageDown: return 0x22; case Del: return 0x2E;
                default: break;
                }
                if (sc >= F1 && sc <= F1 + 9) return 0x70 + (sc - F1);
                if (sc >= 0x02 && sc <= 0x0B) return sc == 0x0B ? '0' : '1' + (sc - 0x02);
                static const char rowQ[] = "QWERTYUIOP", rowA[] = "ASDFGHJKL", rowZ[] = "ZXCVBNM";
                if (sc >= 0x10 && sc <= 0x19) return rowQ[sc - 0x10];
                if (sc >= 0x1E && sc <= 0x26) return rowA[sc - 0x1E];
                if (sc >= 0x2C && sc <= 0x32) return rowZ[sc - 0x2C];
                return 0;
            }

            int Resolve(int sc)
            {
#if defined(_WIN32)
                const UINT code = (sc & 0xE000) == 0xE000 ? static_cast<UINT>(0xE000 | (sc & 0xFF)) : static_cast<UINT>(sc & 0xFF);
                const UINT vk = MapVirtualKeyExW(code, MAPVK_VSC_TO_VK_EX, GetKeyboardLayout(0));
                if (vk > 0 && vk < 256) return static_cast<int>(vk);
#endif
                return FallbackVk(sc);
            }
        }

        const Binding& Get(GameAction a) { return Table[static_cast<int>(a)]; }
        int Count() { return static_cast<int>(GameAction::Count); }
        const Binding& At(int i) { return Table[i]; }

        int DigitKey(int digit) { return digit == 0 ? 0x0B : 0x01 + digit; }

        int VirtualKey(int scanCode)
        {
            if (scanCode <= 0) return 0;
#if defined(_WIN32)
            // Düzen başına küçük önbellek: tarama kodu 0..0xFF ve 0xE0xx → 512 giriş.
            static HKL cachedLayout = nullptr;
            static int table[512];
            const HKL layout = GetKeyboardLayout(0);
            if (layout != cachedLayout)
            {
                cachedLayout = layout;
                for (int& v : table) v = -1;
            }
            const int slot = ((scanCode & 0xE000) == 0xE000 ? 256 : 0) + (scanCode & 0xFF);
            if (table[slot] < 0) table[slot] = Resolve(scanCode);
            return table[slot];
#else
            return FallbackVk(scanCode);
#endif
        }

        std::string KeyName(int scanCode)
        {
            if (scanCode <= 0) return {};
            // Karakter üretmeyen tuşların adı dilden bağımsız (Windows bunları sistem diline göre, çoğu kez İngilizce verir);
            // sağ / sol değiştiriciler tek ad.
            switch (scanCode)
            {
            case ArrowUp: return "\xE2\x86\x91";      // ↑
            case ArrowDown: return "\xE2\x86\x93";    // ↓
            case ArrowLeft: return "\xE2\x86\x90";    // ←
            case ArrowRight: return "\xE2\x86\x92";   // →
            case Space: return "Boşluk";
            case LShift: case RShift: return "Shift";
            case LCtrl: case RCtrl: return "Ctrl";
            case Esc: return "Esc";
            case Del: return "Delete";
            case End: return "End";
            case NumAdd: return "Num +";
            case NumSub: return "Num −";
            case NumMul: return "Num *";
            case NumDiv: return "Num /";
            default: break;
            }
#if defined(_WIN32)
            const LONG lparam = static_cast<LONG>((scanCode & 0xFF) << 16) | ((scanCode & 0xE000) == 0xE000 ? (1 << 24) : 0);
            wchar_t name[64] = {};
            const int n = GetKeyNameTextW(lparam, name, 64);
            if (n > 0)
            {
                // Tek karakterli adlar büyük harfle, klavye düzeninin dil kuralıyla (Türkçe: "i" → "İ", "ğ" → "Ğ").
                if (n == 1)
                {
                    const LANGID lang = LOWORD(reinterpret_cast<UINT_PTR>(GetKeyboardLayout(0)));
                    wchar_t upper[4] = {};
                    if (LCMapStringW(MAKELCID(lang, SORT_DEFAULT), LCMAP_UPPERCASE | LCMAP_LINGUISTIC_CASING, name, 1, upper, 4) == 1)
                        name[0] = upper[0];
                }
                char utf8[256] = {};
                const int m = WideCharToMultiByte(CP_UTF8, 0, name, n, utf8, sizeof(utf8) - 1, nullptr, nullptr);
                if (m > 0) return std::string(utf8, static_cast<size_t>(m));
            }
#endif
            const int vk = FallbackVk(scanCode);
            if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, static_cast<char>(vk));
            return "?";
        }

        std::string KeysText(GameAction a)
        {
            const Binding& b = Get(a);
            if (a == GameAction::AttitudeModes) return KeyName(DigitKey(1)) + "–" + KeyName(DigitKey(0));
            std::string out;
            for (int k : b.keys)
            {
                if (k <= 0) continue;
                const std::string n = KeyName(k);
                if (!out.empty() && out.find(n) != std::string::npos) continue;   // sol / sağ Shift aynı adı taşır
                if (!out.empty()) out += " / ";
                out += n;
            }
            return out;
        }

        bool Down(const ScriptInputState& s, GameAction a)
        {
            if (a == GameAction::AttitudeModes) return false;
            for (int k : Get(a).keys)
            {
                const int vk = VirtualKey(k);
                if (vk > 0 && s.down[vk]) return true;
            }
            return false;
        }

        bool Pressed(const ScriptInputState& s, GameAction a)
        {
            if (a == GameAction::AttitudeModes) return false;
            for (int k : Get(a).keys)
            {
                const int vk = VirtualKey(k);
                if (vk > 0 && s.pressed[vk]) return true;
            }
            return false;
        }

        bool DigitPressed(const ScriptInputState& s, int digit)
        {
            const int vk = VirtualKey(DigitKey(digit));
            return vk > 0 && s.pressed[vk];
        }

        void Press(ScriptInputState& s, GameAction a, bool pressedThisFrame)
        {
            const int vk = VirtualKey(Get(a).keys[0]);
            if (vk <= 0) return;
            s.down[vk] = true;
            if (pressedThisFrame) s.pressed[vk] = true;
        }
    }
}

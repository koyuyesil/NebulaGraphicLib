// Artemis II (1–11 Nisan 2026) bölüm kuralları. Yalnız içerik: araç dinamiği, kumanda, otomatik yönelim, plan ve HUD motordadır
// (VehicleController, PilotAssist). Sahneler: Scenes/ArtemisII/*.nscene; tarihler: Missions/ArtemisII/mission.json.
//
//   ArtemisLaunch LC-39B'den SLS kalkışı (1 Nisan 2026, 22:35 UTC). Tırmanma motorun otonom güdümüyle (AscentGuidance): SRB'ler,
//                 kaçış kulesi ve çekirdek kat ayrılır. Çekirdek ayrıldığında yörünge NASA'nın ilk yörüngesine (27,9 × 2 220,9 km)
//                 yakınsa aynı sahnede yörünge aşaması başlar (ArtemisOrbit'in kuralları); Orion ICPS'ten ayrılınca başarı.
//                 Kanatlar, kademeler ve konuk araç baştan sahnededir. Oyuncu istediği eksende elle kumandaya geçebilir.
//   ArtemisOrbit  Yalnız yörünge aşaması (Scenes/Test/Yorunge.nscene): çekirdek kat ayrıldıktan sonra ICPS iki yanma yapar: yerötede
//                 yerberiyi 185 km'ye, yerberide yeröteyi 70 000 km'ye (otonom, ApsisManeuver). Ardından Orion ICPS'ten ayrılır.
//                 Yüksek Dünya yörüngesi 185 × 70 000 km'ye yakınsa başarı. Süzülüşte zaman hızlandırılabilir.
//   ArtemisReturn Dönüş yolunda, giriş arayüzüne (EI, 121,9 km) 5 sa 10 dk kala; öngörülen giriş açısı −6,9° (çok dik).
//                 Uçuş bilgisayarı (EntryTargeting) RTC-3 ile açıyı −6,0°'ye getirir, EI'den 20 dk önce servis modülünü
//                 ayırır, gerekirse kapsül iticileriyle son ince ayarı yapar. EI'yi −6,0° ± 0,4° ile ve servis modülü
//                 ayrılmış olarak geçersen başarı.
//   ArtemisTli    Yüksek Dünya yörüngesinde (185 × 70 000 km) Orion; yerberide ~388 m/s ileri yanma (TLI), otonom (ApsisManeuver,
//                 yakın geçiş yanması; oyuncu elle kumandaya geçebilir). Ay'ın etki alanına
//                 girildiğinde öngörülen yakın geçiş 2 000–20 000 km ise başarı. TLI'dan sonra zaman hızlandırılabilir.
//   ArtemisFlyby  Ay'a 10 saat kala, TLI eksik yanmış yörüngede. Uçuş bilgisayarı 10. dakikada düzeltme yanması yapar (ApsisManeuver, yol düzeltmesi):
//                 Ay yüzeyinden 6 544 km irtifada geçiş ve Dünya'ya dönüş. En yakın noktada değerlendirilir; ölçüt dönüş yoludur.
#include "NebulaScript.h"

#include <cmath>
#include <cstdio>
#include <string>

using namespace Nebula::Scripting;

namespace
{
    // Yakın yörüngede (merkeze en çok 6,61 yarıçap: Dünya'da yer eşzamanlı yörünge) yüzeyden irtifa, ötesinde uzaklık yazılır.
    bool Yakin(double merkeze, double yaricap) { return merkeze <= 6.61 * yaricap; }
    constexpr double EarthMeanRadius = 6371000.0;

    std::string Kilometre(double m)
    {
        char b[40];
        if (std::fabs(m) < 10000.0) std::snprintf(b, sizeof(b), "%.0f m", m);
        else std::snprintf(b, sizeof(b), "%.0f km", m / 1000.0);
        return b;
    }

    constexpr double MoonRadius = 1737400.0;   // m (IAU)

    class ArtemisBolumu : public Script
    {
    protected:
        void Setup()
        {
            m_earth = Find("Dünya");
            m_moon = Find("Ay");
            SetTarget(m_moon);
            SetCameraView(25.0f, 0.0f, 12.0f);
        }
        double MoonDistance() const
        {
            if (!m_moon) return 0.0;
            const NebulaDVec3 a = m_moon.PositionD(), p = PositionD();
            return std::sqrt((a.x - p.x) * (a.x - p.x) + (a.y - p.y) * (a.y - p.y) + (a.z - p.z) * (a.z - p.z));
        }
        // Dünya atmosferi (100 km altı) ve Ay'a çarpma
        bool Hazards(const NebulaOrbitState& o)
        {
            if (m_done || !o.valid) return m_done;
            if (m_earth && o.body == m_earth.Id() && o.altitude < 100e3) return Finish(false, "Atmosfere girildi (100 km altı).");
            if (m_moon && MoonDistance() < MoonRadius + 2000.0) return Finish(false, "Orion Ay'a çarptı.");
            return false;
        }
        bool Finish(bool success, const char* message)
        {
            m_done = true;
            if (success) Win(message);
            else Lose(message);
            return true;
        }
        EntityRef m_earth, m_moon;
        bool m_done = false;
    };
}

class ArtemisTli : public ArtemisBolumu
{
public:
    void OnCreate() override
    {
        Setup();
        Log("Artemis II · Ay'a geçiş yanması (TLI, 2 Nisan 2026, 23:49 UTC): Orion yüksek Dünya yörüngesinde, yerberiye ~18 dakika. "
            "Uçuş bilgisayarı yanmayı kendisi yapar: yerberide ~388 m/s, Ay'ın 4 gün sonraki konumuna göre. Zamanı F6 ile hızlandırabilirsin; "
            "yanmaya yaklaşınca hızlandırma kendiliğinden düşer. F3: harita, rotayı ve Ay'ın geçiş anındaki yerini gösterir.");
    }
    void OnUpdate(float) override
    {
        const NebulaOrbitState o = OrbitState();
        if (Hazards(o)) return;
        if (o.valid && m_earth && o.body == m_earth.Id())
            Hud("Yörünge", "yerberi %s · yeröte %s", Kilometre(o.periapsisAltitude).c_str(),
                std::isfinite(o.apoapsisAltitude) ? Kilometre(o.apoapsisAltitude).c_str() : "kaçış");
        Hud("Ay'a uzaklık", "%s", Kilometre(MoonDistance()).c_str());
        if (!m_done && o.valid && m_moon && o.body == m_moon.Id())
        {
            char message[200];
            const double alt = o.periapsisAltitude;
            if (alt > 2000e3 && alt < 20000e3)
            {
                AddScore(1000);
                std::snprintf(message, sizeof(message), "Ay'ın etki alanındasınız; geçişte Ay yüzeyinden irtifa %s olacak (Artemis II: 6 544 km).",
                    Kilometre(alt).c_str());
                Finish(true, message);
            }
            else
            {
                std::snprintf(message, sizeof(message), "Geçişte Ay yüzeyinden irtifa %s olacak: hedef 2 000–20 000 km.", Kilometre(alt).c_str());
                Finish(false, message);
            }
        }
    }
};
NEBULA_SCRIPT(ArtemisTli)

class ArtemisFlyby : public ArtemisBolumu
{
public:
    void OnCreate() override
    {
        Setup();
        Log("Artemis II · Ay yakın geçişi (6 Nisan 2026): ayrılış yanması biraz eksik kaldı; bu yol Dünya'nın yanından geçer ama atmosfere "
            "girmez. Uçuş bilgisayarı 10. dakikada düzeltir: Ay yüzeyinden 6 544 km irtifada geçiş, sonra motorsuz Dünya'ya dönüş. Elle de "
            "yapabilirsin: 5/6 radyal ya da 1/2 ileri-geri yönelimiyle kısa yanmalar (Caps Lock: hassas). F6: hızlandır, F3: harita.");
    }
    void OnUpdate(float) override
    {
        if (Hazards(OrbitState())) return;
        const double d = MoonDistance();
        const NebulaFlybyState f = FlybyState();
        if (d > 0.0)
        {
            if (Yakin(d, MoonRadius)) Hud("Ay yüzeyinden irtifa", "%s", Kilometre(d - MoonRadius).c_str());
            else Hud("Ay'a uzaklık", "%s", Kilometre(d).c_str());
            if (m_earth) Hud("Dünya'ya uzaklık", "%s", Kilometre(EarthDistance()).c_str());
        }
        if (f.valid && f.timeToClosest > 0.0) Hud("Geçişte Ay yüzeyinden irtifa", "%s  (Artemis II: 6 544 km)", Kilometre(f.closestAltitude).c_str());
        if (f.valid) Hud("Dünya'ya dönüş", "%s", ReturnText(f).c_str());
        // En yakın an: uzaklık azalmayı bırakıp artmaya başladığında.
        if (!m_done && m_previous > 0.0 && d > m_previous && m_closing)
        {
            const double alt = m_previous - MoonRadius;
            char message[260];
            const bool home = f.valid && f.returns && f.returnPeriapsisAltitude > ReturnMin && f.returnPeriapsisAltitude < ReturnMax;
            if (home)
            {
                AddScore(1000 + static_cast<int>(std::fmax(0.0, 1000.0 - std::fabs(alt - 6544e3) / 1000.0)));
                std::snprintf(message, sizeof(message), "Ay'ın uzak yüzünden, yüzeyden %s irtifada geçtiniz (Artemis II: 6 544 km). Dünya'ya dönüş yolundasınız.",
                    Kilometre(alt).c_str());
            }
            else std::snprintf(message, sizeof(message), "Ay yüzeyinden %s irtifada geçtiniz ama yol Dünya'ya girişe uygun değil: %s.", Kilometre(alt).c_str(), ReturnText(f).c_str());
            Finish(home, message);
        }
        m_closing = m_previous > 0.0 ? d < m_previous : true;
        m_previous = d;
    }

private:
    // Dönüş yerberisi (atmosfersiz yolun Dünya'ya en yakın noktası, yüzeye göre). Giriş koridorunun ortası +46 km (giriş açısı −6°).
    // Aralık: geçişten bir gün sonra en çok 5 m/s'lik dönüş düzeltmesiyle koridora getirilebilen yollar (`flyby` testi: 69 km / (m/s)).
    static constexpr double ReturnMin = -250e3, ReturnMax = 350e3;
    static std::string ReturnText(const NebulaFlybyState& f)
    {
        if (!f.valid || !f.returns) return "dönmüyor";
        const double h = f.returnPeriapsisAltitude;
        if (h > ReturnMax) return "ıska: yüzeyden " + Kilometre(h) + " irtifada geçer";
        if (h < ReturnMin) return "çok dik giriş";
        return "atmosfere giriş yolunda";
    }
    double EarthDistance() const
    {
        const NebulaDVec3 a = m_earth.PositionD(), p = PositionD();
        return std::sqrt((a.x - p.x) * (a.x - p.x) + (a.y - p.y) * (a.y - p.y) + (a.z - p.z) * (a.z - p.z));
    }
    double m_previous = 0.0;
    bool m_closing = true;
};
NEBULA_SCRIPT(ArtemisFlyby)

// ---- Yörünge aşaması: ICPS yanmaları ve Orion'un ayrılması ----
namespace
{
    double Distance(const NebulaDVec3& a, const NebulaDVec3& b)
    {
        return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
    }

    class YorungeAsamasi : public Script
    {
    protected:
        void StartOrbit()
        {
            m_icps = Find("ICPS");
            m_icpsDistance = -1.0;
            m_orbitStart = Time();
            Log("Artemis II · Yörünge (çekirdek kat ayrıldı). Uçuş bilgisayarı ICPS ile iki yanma yapacak: yerötede yerberi "
                "yükseltme (185 km), yerberide yeröte yükseltme (70 000 km). Süzülüşte zamanı hızlandırabilirsin; yanmaya yaklaşınca "
                "hızlandırma kendiliğinden azalır.");
        }
        void UpdateOrbit()
        {
            if (m_done) return;
            const NebulaOrbitState o = OrbitState();
            if (!o.valid) return;
            Hud("Yörünge", "yerberi %s · yeröte %s", Kilometre(o.periapsisAltitude).c_str(),
                std::isfinite(o.apoapsisAltitude) ? Kilometre(o.apoapsisAltitude).c_str() : "kaçış");
            if (Yakin(o.altitude + EarthMeanRadius, EarthMeanRadius)) Hud("Dünya yüzeyinden irtifa", "%s", Kilometre(o.altitude).c_str());
            else Hud("Dünya'ya uzaklık", "%s", Kilometre(o.altitude + EarthMeanRadius).c_str());
            // Yanmaların sonu: yerberi ya da yeröte hedefi geçince bir kez duyurulur.
            if (!m_perigeeRaised && o.periapsisAltitude > 150e3)
            {
                m_perigeeRaised = true;
                Log("Yerberi yükseltme yanması tamamlandı (NASA: T+49 dk).");
            }
            if (!m_apogeeRaised && o.apoapsisAltitude > 60000e3)
            {
                m_apogeeRaised = true;
                Log("Yeröte yükseltme yanması tamamlandı (NASA: T+1 sa 48 dk). Orion ICPS'ten ayrılmaya hazırlanıyor.");
            }
            const double t = Time() - m_orbitStart;
            if (o.altitude < 80e3 && t > 5.0) { m_done = true; Lose("Orion atmosfere girdi: yerberi çok alçak."); return; }
            // Bağlı katın uzaklığı sabittir; kat ilk fizik adımında yerleştiği için ilk saniyeden sonra ölçülür.
            if (!m_icps) return;
            const double d = Distance(m_icps.PositionD(), PositionD());
            if (m_icpsDistance < 0.0) { if (t > 1.0) m_icpsDistance = d; return; }
            if (std::fabs(d - m_icpsDistance) <= 3.0) return;
            m_done = true;
            char b[200];
            // Ortalama yarıçapa göre (NASA'nın ekvator yarıçapına göre 185 × 70 000 km'si ≈ 192 × 70 007 km).
            std::snprintf(b, sizeof(b), "Orion ICPS'ten ayrıldı. Yüksek Dünya yörüngesi: %s × %s (NASA: 185 × 70 000 km). Sırada TLI var.",
                Kilometre(o.periapsisAltitude).c_str(), Kilometre(o.apoapsisAltitude).c_str());
            if (o.periapsisAltitude > 150e3 && o.periapsisAltitude < 260e3 && o.apoapsisAltitude > 65000e3 && o.apoapsisAltitude < 75000e3) Win(b);
            else Lose(b);
        }
        bool m_done = false;

    private:
        EntityRef m_icps;
        double m_icpsDistance = -1.0, m_orbitStart = 0.0;
        bool m_perigeeRaised = false, m_apogeeRaised = false;
    };
}

class ArtemisOrbit : public YorungeAsamasi
{
public:
    void OnCreate() override { StartOrbit(); }
    void OnUpdate(float) override { UpdateOrbit(); }
};
NEBULA_SCRIPT(ArtemisOrbit)

// ---- Kalkış ve yörünge (tek sahne) ----
class ArtemisLaunch : public YorungeAsamasi
{
public:
    void OnCreate() override
    {
        m_earth = Find("Dünya");
        const NebulaDVec3 p = PositionD();
        for (Event& e : m_events)
        {
            e.stage = Find(e.name);
            if (e.stage) e.distance = Distance(e.stage.PositionD(), p);
        }
        Log("Artemis II · Kalkış (1 Nisan 2026, 22:35 UTC, LC-39B). Uçuş bilgisayarı tırmanmayı otonom yürütür: düşey "
            "tırmanış, yunuslama, yerçekimi dönüşü, SRB ayrılması, kapalı döngü güdüm ve MECO. Elle bir eksene dokunursan o "
            "eksende kumanda sende olur.");
    }
    void OnUpdate(float) override
    {
        if (m_done) return;
        const double t = Time();
        const NebulaOrbitState o = OrbitState();
        const NebulaDVec3 p = PositionD();
        const Vec3 v = Velocity();
        const int hours = int(t / 3600.0), minutes = int(t / 60.0) % 60, seconds = int(t) % 60;
        if (hours > 0) Hud("Görev zamanı", "T+%d:%02d:%02d", hours, minutes, seconds);
        else Hud("Görev zamanı", "T+%02d:%02d", minutes, seconds);
        if (o.valid && !m_orbit)
        {
            Hud("Dünya yüzeyinden irtifa", "%s · yer hızı %.0f m/s", Kilometre(o.altitude).c_str(), std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z));
            Hud("Yörünge", "yerberi %s · yeröte %s", Kilometre(o.periapsisAltitude).c_str(),
                std::isfinite(o.apoapsisAltitude) ? Kilometre(o.apoapsisAltitude).c_str() : "kaçış");
        }
        // Kat ayrılma olayları: katın araca uzaklığı bağlıyken sabittir.
        for (Event& e : m_events)
        {
            if (!e.stage || !e.stage.Active()) continue;
            if (!e.separated && std::fabs(Distance(e.stage.PositionD(), p) - e.distance) > 3.0)
            {
                e.separated = true;
                if (e.message[0]) Log(e.message);
            }
            // Ayrılan kat yere inince sahneden kalkar.
            if (e.separated && m_earth && Distance(e.stage.PositionD(), m_earth.PositionD()) < EarthMeanRadius) e.stage.SetActive(false);
        }
        if (m_orbit) { UpdateOrbit(); return; }
        if (o.valid && o.altitude < -50.0) { m_done = true; Lose("Araç yere düştü."); return; }
        const Event& core = m_events[3];
        if (core.separated)
        {
            char b[160];
            std::snprintf(b, sizeof(b), "Yörüngeye girildi: %s × %s (NASA: 28 × 2 221 km).", Kilometre(o.periapsisAltitude).c_str(),
                Kilometre(o.apoapsisAltitude).c_str());
            // Ortalama yarıçapa göre: NASA'nın ekvator yarıçapına göre 27,9 × 2 220,9 km'si ≈ 35 × 2 228 km.
            if (o.valid && o.apoapsisAltitude > 2000e3 && o.apoapsisAltitude < 2450e3 && o.periapsisAltitude > -100e3 && o.periapsisAltitude < 200e3)
            {
                Log(b);
                m_orbit = true;
                StartOrbit();
            }
            else { m_done = true; Lose(b); }
            return;
        }
        if (t > 720.0) { m_done = true; Lose("Yörüngeye çıkılamadı (12 dakika)."); }
    }

private:
    static constexpr double EarthMeanRadius = 6371000.0;
    struct Event { const char* name; const char* message; EntityRef stage; double distance = 0.0; bool separated = false; };
    Event m_events[4] = {
        { "SRB sol", "SRB'ler ayrıldı (NASA: T+2:09)." },
        { "SRB sağ", "" },
        { "Kaçış kulesi", "Fırlatma kaçış sistemi atıldı (NASA: T+3:13)." },
        { "Çekirdek kat", "MECO ve çekirdek kat ayrılması (NASA: T+8:01)." },
    };
    EntityRef m_earth;
    bool m_orbit = false;   // çekirdek kat ayrıldı: yörünge aşaması
};

NEBULA_SCRIPT(ArtemisLaunch)

// ---- Dönüş ve servis modülü ayrılması ----
class ArtemisReturn : public Script
{
public:
    void OnCreate() override
    {
        m_earth = Find("Dünya");
        m_sm = Find("Servis modülü");
        Log("Artemis II · Dönüş (10 Nisan 2026). Giriş arayüzüne 5 saat var; öngörülen giriş açısı fazla dik. Uçuş bilgisayarı "
            "RTC-3 düzeltmesini yapacak, girişten 20 dakika önce servis modülünü ayıracak. Süzülüşte zamanı hızlandırabilirsin.");
    }
    void OnUpdate(float) override
    {
        if (m_done || !m_earth) return;
        const NebulaDVec3 p = PositionD(), e = m_earth.PositionD();
        const Vec3 vf = Velocity();
        const double r[3] = { p.x - e.x, p.y - e.y, p.z - e.z }, v[3] = { vf.x, vf.y, vf.z };
        const double rn = std::sqrt(Dot(r, r)), vn = std::sqrt(Dot(v, v));
        // Öngörü (iki cisim, Curtis §2.5): EI'de v² = 2(ε + μ/r), cos γ = h/(r v).
        const double hx = r[1] * v[2] - r[2] * v[1], hy = r[2] * v[0] - r[0] * v[2], hz = r[0] * v[1] - r[1] * v[0];
        const double h = std::sqrt(hx * hx + hy * hy + hz * hz);
        const double energy = 0.5 * vn * vn - Mu / rn;
        const double vEI = std::sqrt(std::fmax(0.0, 2.0 * (energy + Mu / InterfaceRadius)));
        const double c = vEI > 0.0 ? h / (InterfaceRadius * vEI) : 2.0;
        if (c < 1.0) Hud("Öngörülen giriş açısı", "%.2f° (hedef −6,00°)", -std::acos(c) * 57.29577951308232);
        else Hud("Öngörülen giriş açısı", "giriş yok: atmosferi sıyırıp geçer");
        if (Yakin(rn, EarthMeanRadius)) Hud("Dünya yüzeyinden irtifa", "%s · hız %.0f m/s", Kilometre(rn - InterfaceRadius + 121920.0).c_str(), vn);
        else Hud("Dünya'ya uzaklık", "%s · hız %.0f m/s", Kilometre(rn).c_str(), vn);
        // Servis modülü ayrılması: bağlı katın uzaklığı sabittir (ilk saniyeden sonra ölçülür).
        if (m_sm)
        {
            const double d = Distance(m_sm.PositionD(), p);
            if (m_smDistance < 0.0 && Time() > 1.0) m_smDistance = d;
            if (!m_separated && m_smDistance >= 0.0 && std::fabs(d - m_smDistance) > 3.0)
            {
                m_separated = true;
                Log("Servis modülü ayrıldı; ısı kalkanı açıkta (NASA: 23:33 UTC, girişten 20 dk önce).");
            }
            if (m_separated && m_sm.Active() && Distance(m_sm.PositionD(), e) < InterfaceRadius - 60000.0) m_sm.SetActive(false);
        }
        if (rn <= InterfaceRadius)
        {
            m_done = true;
            const double gamma = std::asin(Dot(r, v) / (rn * vn)) * 57.29577951308232;
            char b[200];
            std::snprintf(b, sizeof(b), "Giriş arayüzü (121,9 km): açı %.2f°, hız %.0f m/s (hedef −6,0° ± 0,4°). Sırada atmosfere giriş var.", gamma, vn);
            if (!m_separated) Lose("Servis modülü ayrılmadan atmosfere girildi.");
            else if (std::fabs(gamma + 6.0) <= 0.4) Win(b);
            else Lose(b);
        }
    }

private:
    static constexpr double Mu = 3.986004418e14, InterfaceRadius = 6378137.0 + 121920.0;
    static double Dot(const double a[3], const double b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
    EntityRef m_earth, m_sm;
    double m_smDistance = -1.0;
    bool m_separated = false, m_done = false;
};

NEBULA_SCRIPT(ArtemisReturn)

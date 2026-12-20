// Kaynak: NebulaTests (moon). Ay Görevi: fizik, arazi, yıldızlar, serileştirme, betikler (Visual Studio gerekir)
#include "TestRegistry.h"
// Aşama 3 konsol testleri: Ay yerçekimi, değişken kütle, ışın, tetik, Ay Görevi betiğinin uçtan uca çalışması.
#include "Editor/ScenePresets.h"
#include "Engine/Gameplay/GameplaySystem.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Physics/CraterTerrain.h"
#include "Engine/Physics/ReliefMap.h"
#include "Engine/Physics/Ephemeris.h"
#include "Runtime/Assets/TerrainMesh.h"
#include "Runtime/Rendering/PlanetRenderer.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Geometry/PrimitiveFactory.h"
#include "Engine/Assets/ModelImporter.h"
#include "Engine/Graphics/Pbr/StarField.h"
#include "Engine/Scene/SceneSerializer.h"
#include <fstream>
#include <sstream>
#include "Engine/Graphics/Mesh/LitMesh.h"
#include "Engine/Scripting/ScriptCompiler.h"
#include "Engine/Scripting/ScriptSystem.h"
#include "Runtime/Scene/SceneRuntime.h"
#include "Runtime/Project/GameProject.h"
#include <chrono>
#include <cstring>
#include <immintrin.h>
#include "Engine/Math/Half.h"
#include <cmath>
#include <cstdio>
#include <filesystem>
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d3dcompiler.lib")
#pragma comment(lib, "opengl32.lib")

namespace
{

using namespace Nebula;
static int failures = 0;
static void Check(bool ok, const char* what, double got = 0, double want = 0)
{
    std::printf("  %s: %s", ok ? "tamam" : "BAŞARISIZ", what);
    if (got != 0 || want != 0) std::printf("  (ölçülen %.6g, beklenen %.6g)", got, want);
    std::printf("\n");
    if (!ok) ++failures;
}

static Scene MoonScene()
{
    Scene s;
    s.environment.mode = SimulationMode::Physics;
    s.environment.gravity[0] = 0; s.environment.gravity[1] = -1.62; s.environment.gravity[2] = 0;
    s.environment.mutualGravity = false;
    s.environment.restitution = 0.1;
    Entity& g = s.CreateEntity("Zemin");
    g.collider = ColliderComponent{};
    g.collider->shape = ColliderShape::Plane;
    return s;
}

int Run([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    if (argc >= 3 && std::string(argv[2]) == "--generate")
    {
        // Örnek proje: Scenes/AyGorevi.nscene + game.json (varsa game.json'a dokunmaz)
        const std::filesystem::path root = std::filesystem::u8path(argv[1]);
        std::filesystem::create_directories(root / "Scenes");
        std::filesystem::current_path(root);   // topoğrafya haritası içerik köküne göreli
        Scene s;
        NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::MoonLanding);
        s.name = "Ay Görevi";
        std::string err;
        if (!SceneSerializer::Save(s, (root / "Scenes" / "AyGorevi.nscene").u8string(), &err)) { std::printf("sahne: %s\n", err.c_str()); return 1; }
        {
            struct Extra { NebulaApp::ScenePreset preset; const char* name; const char* file; };
            const Extra extras[] = {
                { NebulaApp::ScenePreset::MoonAscentToOrion, "Ay'dan Orion'a", "AydanOrion.nscene" },
                { NebulaApp::ScenePreset::OrionRendezvous, "Orion'la buluşma", "OrionBulusma.nscene" },
                { NebulaApp::ScenePreset::OrionToMoon, "Orion'dan Ay'a", "OriondanAy.nscene" },
                { NebulaApp::ScenePreset::IssToMoon, "ISS'den Ay'a", "IssdenAya.nscene" },
                { NebulaApp::ScenePreset::MoonToIss, "Ay'dan ISS'ye", "AydanIss.nscene" } };
            for (const Extra& x : extras)
            {
                Scene e;
                NebulaApp::BuildScenePreset(e, x.preset);
                e.name = x.name;
                if (!SceneSerializer::Save(e, (root / "Scenes" / x.file).u8string(), &err)) { std::printf("sahne: %s\n", err.c_str()); return 1; }
            }
        }
        const auto gj = root / "game.json";
        if (!std::filesystem::exists(gj))
        {
            NebulaApp::GameProject p;
            p.name = "Ay Görevi";
            p.developer = "NebulaGraphicLib";
            p.about = "Ay modülünü yakıtı bitmeden pistin üzerine yumuşakça indir. Ay yüzeyinde g = 1,62 m/s²; atmosfer yok.";
            NebulaApp::GameLevel l;
            l.title = "Ay'a iniş";
            l.description = "150 m yükseklikten pistin üzerine 2 m/s'den yavaş in.";
            l.scene = "Scenes/AyGorevi.nscene";
            p.levels.push_back(l);
            p.menu.subtitle = "Kontrollü iniş benzetimi";
            const float accent[4] = { 0.95f, 0.72f, 0.25f, 1.0f };
            std::copy(accent, accent + 4, p.menu.accent);
            if (!p.Save(gj.u8string(), &err)) { std::printf("proje: %s\n", err.c_str()); return 1; }
        }
        std::printf("oluşturuldu\n");
        return 0;
    }
    if (argc >= 2) std::filesystem::current_path(std::filesystem::u8path(argv[1]));
    const double g = 1.62;
    std::printf("[1] Serbest düşüş (fizik modu, g = 1,62 m/s²)\n");
    {
        Scene s = MoonScene();
        Entity& b = s.CreateEntity("Top");
        const double r = 1.5, h = 100.0;
        b.transform.position = { 0, float(h + r), 0 };
        b.rigidBody = RigidBodyComponent{};
        b.rigidBody->mass = 1000;
        b.rigidBody->mutualGravity = false;
        b.collider = ColliderComponent{};
        b.collider->radius = float(r);
        PhysicsWorld w;
        double t = 0, impact = -1, impactTime = -1;
        const double dt = 1.0 / 60.0;
        while (t < 20 && impact < 0)
        {
            w.Update(s, dt);
            t += dt;
            for (const ContactEvent& c : w.Contacts()) { impact = c.speed; impactTime = w.GetDiagnostics().time; }
        }
        const double v = std::sqrt(2 * g * h), T = std::sqrt(2 * h / g);
        Check(std::fabs(impact - v) < 1e-6, "çarpma hızı √(2gh)", impact, v);
        Check(std::fabs(impactTime - T) <= dt + 1e-9, "çarpma anı √(2h/g) (olay karenin sonunda raporlanır)", impactTime, T);
    }

    std::printf("[2] Değişken kütleli itki: Δv = Isp g0 ln(m0/m1) (yerçekimsiz)\n");
    {
        Scene s = MoonScene();
        s.environment.gravity[1] = 0.0;
        Entity& b = s.CreateEntity("Roket");
        b.transform.position = { 0, 100, 0 };
        b.rigidBody = RigidBodyComponent{};
        b.rigidBody->mutualGravity = false;
        const double dry = 2150, fuel0 = 400, F = 9000, isp = 311, g0 = 9.80665;
        double fuel = fuel0;
        PhysicsWorld w;
        // Betikteki gibi: kare başında kütle ve kuvvet yazılır, fizik kare boyunca sabit alır.
        // Kare 1/240 s = fizik adımı: kütle her adımda güncellenir (yakıt kare içinde sabit kabulü en küçük).
        const double dt = 1.0 / 240.0;
        while (fuel > 0)
        {
            const double burn = std::min(F / (isp * g0) * dt, fuel);
            const double thrust = F * burn / (F / (isp * g0) * dt);
            Entity& e = *s.Find(b.id);
            e.rigidBody->mass = dry + fuel - 0.5 * burn;   // adım ortası kütle (orta nokta kuralı)
            e.rigidBody->externalForce[1] = thrust;
            w.Update(s, dt);
            fuel -= burn;
        }
        const double dv = s.Find(b.id)->rigidBody->velocity[1];
        const double want = isp * g0 * std::log((dry + fuel0) / dry);
        Check(std::fabs(dv - want) / want < 1e-5, "Tsiolkovsky Δv", dv, want);
    }

    std::printf("[3] Işın atma\n");
    {
        Scene s = MoonScene();
        Entity& rock = s.CreateEntity("Kaya");
        rock.transform.position = { 10, 0, 0 };
        rock.collider = ColliderComponent{};
        rock.collider->radius = 2;
        const double o[3] = { 0, 50, 0 }, down[3] = { 0, -1, 0 };
        double d = 0; EntityId id = InvalidEntity;
        bool hit = RaycastColliders(s, o, down, 1000, d, id);
        Check(hit && std::fabs(d - 50) < 1e-9, "düzleme dik ışın", d, 50);
        const double o2[3] = { 0, 0.0, 0 }, right[3] = { 1, 0, 0 };
        const double o3[3] = { 0, 1e-3, 0 };
        hit = RaycastColliders(s, o3, right, 100, d, id);
        std::printf("    isabet=%d id=%u kaya=%u\n", int(hit), unsigned(id), unsigned(s.Entities().back().id));
        Check(hit && std::fabs(d - std::sqrt(4.0 - 1e-6) * 0 - (10.0 - std::sqrt(4.0 - 1e-6))) < 1e-9, "küreye yatay ışın (10 - √(r² - y²))", d, 10.0 - std::sqrt(4.0 - 1e-6));
        (void)o2;
        const double up[3] = { 0, 1, 0 };
        Check(!RaycastColliders(s, o, up, 1000, d, id), "yukarı ışın isabetsiz");
    }

    std::printf("[4] Tetik bölgesi (kazandırır)\n");
    {
        Scene s = MoonScene();
        Entity& t = s.CreateEntity("Hedef");
        t.transform.position = { 0, 5, 0 };
        t.trigger = TriggerComponent{};
        t.trigger->action = TriggerAction::Win;
        t.trigger->message = "hedefe ulaşıldı";
        const EntityId triggerId = t.id;
        Entity& b = s.CreateEntity("Top");
        b.transform.position = { 0, 20, 0 };
        b.rigidBody = RigidBodyComponent{};
        b.rigidBody->mutualGravity = false;
        b.collider = ColliderComponent{};
        b.collider->radius = 0.5f;
        PhysicsWorld w;
        GameplaySystem gp;
        int events = 0;
        for (int i = 0; i < 600 && !gp.Ended(); ++i)
        {
            gp.PrePhysics(s, GameInput{}, 1 / 60.0);
            w.Update(s, 1 / 60.0);
            gp.PostPhysics(s, 1 / 60.0);
            events += int(gp.TriggerEvents().size());
        }
        const double y = s.Find(b.id)->transform.position.y;
        Check(gp.State().finished && gp.State().message == "hedefe ulaşıldı" && events == 1, "giriş olayı ve görev sonu");
        Check(y <= 6.5 + 0.2 && y > 5.0, "giriş anında küre yüzeyi kutuya değiyor", y, 6.5);
        // Gidiş-dönüş
        const std::string text = SceneSerializer::ToText(s);
        Scene back;
        std::string err;
        const bool loaded = SceneSerializer::FromText(back, text, &err);
        if (!loaded) std::printf("    hata: %s\n", err.c_str());
        for (auto& e : back.Entities()) std::printf("    yüklendi: %s id=%u tetik=%d\n", e.name.c_str(), unsigned(e.id), int(bool(e.trigger)));
        Check(loaded && back.Find(triggerId) && back.Find(triggerId)->trigger &&
            back.Find(triggerId)->trigger->message == "hedefe ulaşıldı" && back.Find(triggerId)->trigger->action == TriggerAction::Win, "tetik serileştirme");
    }

    std::printf("[6] Radyal kütleçekim: kinematik Ay (GM = 4,9028e12), 100 m'den düşüş\n");
    {
        const double R = 1737400.0, GM = 4.9028e12, h = 100.0, r = 1.5;
        Scene s;
        s.environment.mode = SimulationMode::Physics;
        s.environment.gravity[1] = 0.0;
        s.environment.mutualGravity = true;
        s.environment.restitution = 0.1;
        Entity& moon = s.CreateEntity("Ay");
        moon.transform.position = { 0.0f, float(-R), 0.0f };
        moon.rigidBody = RigidBodyComponent{};
        moon.rigidBody->mass = GM / Scene::GravitationalConstant;
        moon.rigidBody->kinematic = true;
        moon.rigidBody->useGravity = false;
        moon.collider = ColliderComponent{};
        moon.collider->radius = float(R);
        Entity& b = s.CreateEntity("Modül");
        b.transform.position = { 0.0f, float(h + r), 0.0f };
        b.rigidBody = RigidBodyComponent{};
        b.rigidBody->mass = 2500;
        b.rigidBody->useGravity = false;
        b.collider = ColliderComponent{};
        b.collider->radius = float(r);
        PhysicsWorld w;
        double impact = -1;
        for (int i = 0; i < 60 * 30 && impact < 0; ++i)
        {
            w.Update(s, 1.0 / 60.0);
            for (const ContactEvent& c : w.Contacts()) impact = c.speed;
        }
        // Enerji korunumu: v² = 2 GM (1/(R + r) − 1/(R + r + h))
        const double want = std::sqrt(2.0 * GM * (1.0 / (R + r) - 1.0 / (R + r + h)));
        Check(std::fabs(impact - want) < 1e-4, "çarpma hızı (enerji korunumu)", impact, want);
        Check(std::fabs(GM / (R * R) - 1.6242) < 1e-3, "yüzey çekimi GM/R² ≈ 1,624 m/s²", GM / (R * R), 1.6242);
        const double o[3] = { 3.0, 50.0, -4.0 }, down[3] = { 0, -1, 0 };
        double d = 0; EntityId id = InvalidEntity;
        const bool hit = RaycastColliders(s, o, down, 1000, d, id, b.id);
        const double surf = std::sqrt(R * R - 9.0 - 16.0) - R;
        Check(hit && std::fabs(d - (50.0 - surf)) < 1e-6, "Ay küresine düşey ışın", d, 50.0 - surf);
    }

    std::printf("[7] Gezegen yüzeyi ağı küre üzerinde\n");
    {
        auto pipeline = Nebula::Geometry::CreateDefaultPrimitivePipeline();
        const Nebula::Geometry::PrimitiveData* data = nullptr; Nebula::Geometry::PrimitiveData keep;
        for (auto& generator : pipeline) if (generator->Name() == "Planet Surface") { keep = generator->Generate(); data = &keep; }
        Check(data != nullptr, "üretici kayıtlı");
        if (data)
        {
            double worst = 0, maxTheta = 0;
            for (const auto& v : data->vertices)
            {
                // Ay ölçeğinde (R) yüzeyden sapma, metre
                const double R = 1737400.0;
                const double x = v.x * R, y = v.y * R, z = v.z * R;
                const double dist = std::sqrt(x * x + (y + R) * (y + R) + z * z);
                worst = std::max(worst, std::fabs(dist - R));
                maxTheta = std::max(maxTheta, std::sqrt(double(v.x) * v.x + double(v.z) * v.z));
            }
            std::printf("    köşe %zu, üçgen %zu, kapsama %.1f km\n", data->vertices.size(), data->triangles.size() / 3, maxTheta * 1737.4);
            Check(worst < 0.25, "köşelerin küreden en büyük sapması < 0,25 m (float yuvarlama)", worst, 0.0);
            // Yakın bölgede (ilk 200 m) duyarlık
            double nearWorst = 0;
            for (const auto& v : data->vertices)
            {
                const double R = 1737400.0, x = v.x * R, z = v.z * R;
                if (x * x + z * z > 200.0 * 200.0) continue;
                const double want = -(x * x + z * z) / (R + std::sqrt(R * R - x * x - z * z));
                nearWorst = std::max(nearWorst, std::fabs(v.y * R - want));
            }
            Check(nearWorst < 1e-4, "200 m içinde yükseklik hatası < 0,1 mm", nearWorst, 0.0);
        }
    }

    std::printf("[8] Üretilen modeller (glTF içe aktarıcı)\n");
    if (argc >= 2)
    {
        const std::filesystem::path dir = std::filesystem::u8path(argv[1]) / "Assets" / "Models" / "AyGorevi";
        int count = 0, bad = 0;
        for (const auto& f : std::filesystem::directory_iterator(dir))
        {
            Nebula::Geometry::PrimitiveData d; Nebula::ModelInfo info; std::string err;
            const bool ok = Nebula::ModelImporter::Import(f.path().u8string(), d, &info, &err);
            const auto lit = Nebula::Geometry::PrepareLitMesh(d, 40.0f);
            std::printf("    %-20s %s üçgen %5zu malzeme %zu normal %d uyarı %zu  kapalı %d yönelim %d dışa %d hacim %.3f\n", f.path().filename().u8string().c_str(),
                ok ? "" : ("HATA " + err).c_str(), info.triangles, info.materials.size(), int(info.hasNormals), info.warnings.size(),
                int(lit.mass.closed), int(lit.mass.consistentWinding), int(lit.mass.outwardOriented), lit.mass.volume);
            for (auto& w : info.warnings) std::printf("      uyarı: %s\n", w.c_str());
            ++count; if (!ok || info.triangles == 0) ++bad;
        }
        Check(count >= 15 && bad == 0, "tüm modeller okundu");
    }

    std::printf("[9] Yıldız alanı\n");
    {
        using SF = Nebula::Pbr::StarField;
        // Güneş B−V = 0,65 → ~5800 K (Ballesteros 2012 Güneş için 5777 K'ya yakın verir).
        const double tSun = SF::TemperatureFromBV(0.65);
        Check(std::fabs(tSun - 5780.0) < 120.0, "B−V 0,65 → T (Güneş ~5780 K)", tSun, 5780.0);
        float rgb[3];
        SF::BlackbodyRgb(6504.0, rgb);    // D65'e yakın kara cisim: beyaza yakın
        const double y = 0.2126 * rgb[0] + 0.7152 * rgb[1] + 0.0722 * rgb[2];
        std::printf("    6504 K rgb = (%.3f, %.3f, %.3f)  Y = %.4f\n", rgb[0], rgb[1], rgb[2], y);
        Check(std::fabs(y - 1.0) < 0.02 && std::fabs(rgb[0] - rgb[2]) < 0.12, "6504 K ≈ beyaz, Y = 1");
        float hot[3], cool[3];
        SF::BlackbodyRgb(SF::TemperatureFromBV(-0.3), hot);
        SF::BlackbodyRgb(SF::TemperatureFromBV(1.6), cool);
        Check(hot[2] > hot[0] && cool[0] > cool[2], "sıcak yıldız mavi, soğuk yıldız kırmızı");

        auto apply = [](const double m[9], const double v[3], double o[3]) { for (int r = 0; r < 3; ++r) o[r] = m[r * 3] * v[0] + m[r * 3 + 1] * v[1] + m[r * 3 + 2] * v[2]; };
        auto orthonormal = [](const double m[9]) {
            double e = 0; for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) { double d = 0; for (int k = 0; k < 3; ++k) d += m[i * 3 + k] * m[j * 3 + k]; e = std::max(e, std::fabs(d - (i == j))); } return e; };
        double m[9], o[3];
        const double pole[3] = { 0, 0, 1 };
        SF::CelestialToLocal(0.0, 90.0, 41.0, 77.0, m);
        apply(m, pole, o);
        Check(orthonormal(m) < 1e-12 && std::fabs(o[0]) < 1e-12 && std::fabs(o[1] - std::sin(41.0 * 3.14159265358979 / 180)) < 1e-12 && o[2] < 0,
            "Dünya: gök kutbu kuzeyde (−Z), yükseklik = enlem", std::asin(o[1]) * 180 / 3.14159265358979, 41.0);
        // Yerel yıldız zamanı θ'da sağ açıklığı α = θ olan ekvator yıldızı meridyende, yükseklik 90° − φ, güneyde.
        const double th = 77.0 * 3.14159265358979 / 180;
        const double star[3] = { std::cos(th), std::sin(th), 0 };
        apply(m, star, o);
        Check(std::fabs(o[0]) < 1e-12 && std::fabs(std::asin(o[1]) * 180 / 3.14159265358979 - 49.0) < 1e-9 && o[2] > 0, "meridyendeki ekvator yıldızı: yükseklik 90° − φ, güneyde (+Z)", std::asin(o[1]) * 180 / 3.14159265358979, 49.0);
        // Doğudaki yıldız: α = θ + 90° (saat açısı −90°) → doğu ufkunda.
        const double east[3] = { std::cos(th + 1.5707963267949), std::sin(th + 1.5707963267949), 0 };
        apply(m, east, o);
        Check(o[0] > 0.999999 && std::fabs(o[1]) < 1e-9, "saat açısı −90°: doğu ufku (+X)", o[0], 1.0);
        // Dönüşüm bir dönme olmalı (det +1): yansıma gökyüzünü aynalar (takımyıldızlar ters görünür).
        {
            SF::CelestialToLocal(0.0, 90.0, 41.0, 77.0, m);
            const double det = m[0] * (m[4] * m[8] - m[5] * m[7]) - m[1] * (m[3] * m[8] - m[5] * m[6]) + m[2] * (m[3] * m[7] - m[4] * m[6]);
            Check(std::fabs(det - 1.0) < 1e-12, "yerel dönüşüm sağ elli dönme (det = +1)", det, 1.0);
        }
        // Ay: kutbu (269,9949°, 66,5392°) yükseklik = enlem.
        SF::CelestialToLocal(269.9949, 66.5392, 20.0, 120.0, m);
        const double a = 269.9949 * 3.14159265358979 / 180, d = 66.5392 * 3.14159265358979 / 180;
        const double mp[3] = { std::cos(d) * std::cos(a), std::cos(d) * std::sin(a), std::sin(d) };
        apply(m, mp, o);
        Check(orthonormal(m) < 1e-12 && std::fabs(std::asin(o[1]) * 180 / 3.14159265358979 - 20.0) < 1e-9 && std::fabs(o[0]) < 1e-9, "Ay kutbu: yükseklik 20°, kuzeyde");

        if (argc >= 2)
        {
            std::ifstream f(std::filesystem::u8path(argv[1]) / "Assets" / "Sky" / "bsc5_stars.csv", std::ios::binary);
            std::stringstream text; text << f.rdbuf();
            std::vector<Nebula::Pbr::StarRecord> stars; std::string err;
            const bool ok = SF::ParseCatalog(text.str(), stars, &err);
            const auto brightest = std::min_element(stars.begin(), stars.end(), [](auto& x, auto& y) { return x.vmag < y.vmag; });
            std::printf("    %zu yıldız; en parlak: α %.3f° δ %.3f° V %.2f B−V %.2f\n", stars.size(), brightest->raDeg, brightest->decDeg, brightest->vmag, brightest->bv);
            // Sirius (α CMa), J2000: α = 6s45d08,9s = 101,287°, δ = −16°42′58″ = −16,716°, V = −1,46.
            Check(ok && stars.size() == 9096 && std::fabs(brightest->raDeg - 101.287) < 0.01 && std::fabs(brightest->decDeg + 16.716) < 0.01 && brightest->vmag == -1.46f,
                "katalog: 9096 yıldız, en parlak Sirius");
        }
        Nebula::Scene sc;
        sc.environment.stars = true; sc.environment.starExposureEV = 11.5f; sc.environment.starPoleRaDeg = 269.9949f; sc.environment.starPoleDecDeg = 66.5392f;
        sc.environment.starLatitudeDeg = -12.5f; sc.environment.starLocalAngleDeg = 33.0f; sc.environment.starCatalog = "Assets/Sky/yıldız kataloğu.csv";
        Nebula::Scene back; std::string err;
        const bool ok = Nebula::SceneSerializer::FromText(back, Nebula::SceneSerializer::ToText(sc), &err);
        const auto& e = back.environment;
        Check(ok && e.stars && e.starExposureEV == 11.5f && e.starPoleRaDeg == 269.9949f && e.starPoleDecDeg == 66.5392f && e.starLatitudeDeg == -12.5f
            && e.starLocalAngleDeg == 33.0f && e.starCatalog == "Assets/Sky/yıldız kataloğu.csv", "yıldız ayarları serileştirme gidiş-dönüşü (boşluklu yol)");
    }

    std::printf("[10] Krater arazisi (Pike 1977 profili, Gauss-Newton uzaklık, korunumlu ilerleme)\n");
    {
        using namespace Nebula::CraterTerrain;
        // Profil: taban, sınır, süreklilik ve türev
        Check(std::fabs(Profile(0.0) - FloorHeight) < 1e-15, "taban h0 = hr − d = −0,32 Rc", Profile(0.0), FloorHeight);
        Check(Profile(3.0) == 0.0 && std::fabs(Profile(2.999999)) < 1e-9, "x = 3'te sıfır (C¹)");
        Check(std::fabs(Profile(1.0) - (RimHeight - RimRounding / 6.0)) < 1e-12, "sırt hr − k/6 (yuvarlatılmış)", Profile(1.0), RimHeight - RimRounding / 6.0);
        double worstSlope = 0.0;
        for (double x = 0.01; x < 3.0; x += 0.0137)
        {
            double sl = 0.0; Profile(x, &sl);
            const double num = (Profile(x + 1e-6) - Profile(x - 1e-6)) / 2e-6;
            worstSlope = std::max(worstSlope, std::fabs(num - sl));
        }
        Check(worstSlope < 1e-6, "analitik eğim = sayısal türev", worstSlope, 0);

        const double R = 1737400.0, Rc = 20.0;
        std::vector<CraterFeature> craters(1);
        craters[0].radius = Rc;   // yön (0, 1, 0): tepe noktası
        const Shape shape = MakeShape(craters, R);
        const double up[3] = { 0, 1, 0 };
        Check(std::fabs(Height(shape, up) - FloorHeight * Rc) < 1e-9, "merkezde yükseklik −6,4 m", Height(shape, up), FloorHeight * Rc);
        // İşaretli uzaklık: merkezin 10 m üstü
        double n[3], q[3];
        const double p0[3] = { 0, R + FloorHeight * Rc + 10.0, 0 };
        const double D0 = SignedDistance(shape, p0, n, q);
        Check(std::fabs(D0 - 10.0) < 1e-7 && std::fabs(n[1] - 1.0) < 1e-12, "taban üstü uzaklık 10 m", D0, 10.0);
        // Duvar üzerinde: q yüzeyde, p − q normale paralel, uzaklık alanı eğimi = n
        double worstSurf = 0, worstPar = 0, worstGrad = 0;
        for (int i = 0; i < 200; ++i)
        {
            const double ang = i * 0.731, rad = 2.0 + (i % 37) * 1.3, hgt = -8.0 + (i % 11) * 1.7;
            const double p[3] = { rad * std::cos(ang), R + hgt, rad * std::sin(ang) };
            const double D = SignedDistance(shape, p, n, q);
            const double ql = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
            const double qu[3] = { q[0] / ql, q[1] / ql, q[2] / ql };
            worstSurf = std::max(worstSurf, std::fabs(ql - R - Height(shape, qu)));
            const double d[3] = { p[0] - q[0], p[1] - q[1], p[2] - q[2] };
            const double cx = d[1] * n[2] - d[2] * n[1], cy = d[2] * n[0] - d[0] * n[2], cz = d[0] * n[1] - d[1] * n[0];
            worstPar = std::max(worstPar, std::sqrt(cx * cx + cy * cy + cz * cz));
            for (int k = 0; k < 3; ++k)
            {
                double pp[3] = { p[0], p[1], p[2] }, pm[3] = { p[0], p[1], p[2] }, t[3];
                pp[k] += 1e-3; pm[k] -= 1e-3;
                const double grad = (SignedDistance(shape, pp, t) - SignedDistance(shape, pm, t)) / 2e-3;
                worstGrad = std::max(worstGrad, std::fabs(grad - n[k]));
            }
            (void)D;
        }
        Check(worstSurf < 1e-8, "en yakın nokta yüzeyde (m)", worstSurf, 0);
        Check(worstPar < 1e-7, "p − q yüzey normaline paralel (m)", worstPar, 0);
        Check(worstGrad < 1e-5, "∇D = n (sayısal türev, adım 1 mm)", worstGrad, 0);
        // Işın: düşey ve eğik ışınlar yüzeye değer
        double worstRay = 0;
        for (int i = 0; i < 50; ++i)
        {
            const double x = -50.0 + i * 2.1, z = 7.0 - i * 0.6;
            const double o[3] = { x, R + 40.0, z };
            double dir[3] = { 0.3 * std::sin(i * 1.3), -1.0, 0.2 * std::cos(i * 0.7) };
            const double l = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
            for (double& v : dir) v /= l;
            double t = 0;
            if (!Raycast(shape, o, dir, 500.0, t)) { worstRay = 1e9; break; }
            const double hp[3] = { o[0] + t * dir[0], o[1] + t * dir[1], o[2] + t * dir[2] };
            worstRay = std::max(worstRay, std::fabs(SignedDistance(shape, hp, n)));
        }
        Check(worstRay < 1e-5, "küre izleme isabeti yüzeyde (m)", worstRay, 0);

        // Fizik: kraterli kinematik Ay (radyal çekim), kratere bırakılan küre hiç içeri girmez ve tabana oturur.
        auto craterScene = [&](double x, double z, SimulationMode mode) {
            Scene s;
            s.environment.mode = mode;
            s.environment.gravity[1] = 0.0;
            s.environment.mutualGravity = true;
            s.environment.restitution = 0.0;
            Entity& moon = s.CreateEntity("Ay");
            moon.transform.position = { 0.0f, float(-R), 0.0f };
            moon.rigidBody = RigidBodyComponent{};
            moon.rigidBody->mass = 4.9028e12 / Scene::GravitationalConstant;
            moon.rigidBody->kinematic = true;
            moon.rigidBody->useGravity = false;
            moon.collider = ColliderComponent{};
            moon.collider->radius = float(R);
            moon.collider->craters = craters;
            Entity& b = s.CreateEntity("Top");
            b.transform.position = { float(x), 10.0f, float(z) };
            b.rigidBody = RigidBodyComponent{};
            b.rigidBody->mass = 100;
            b.rigidBody->useGravity = false;
            b.collider = ColliderComponent{};
            b.collider->radius = 1.0f;
            return s;
        };
        auto gapOf = [&](const Scene& s) {
            const Entity& b = s.Entities()[1];
            const double p[3] = { b.rigidBody->simPosition[0], b.rigidBody->simPosition[1] + R, b.rigidBody->simPosition[2] };
            double nn[3];
            return SignedDistance(shape, p, nn) - 1.0;
        };
        {
            Scene s = craterScene(0.0, 0.0, SimulationMode::Physics);
            PhysicsWorld w;
            double minGap = 1e9; int contacts = 0;
            for (int i = 0; i < 60 * 12; ++i) { w.Update(s, 1.0 / 60.0); minGap = std::min(minGap, gapOf(s)); contacts += int(w.Contacts().size()); }
            const double y = s.Entities()[1].rigidBody->simPosition[1];
            Check(contacts > 0 && minGap > -1e-6, "fizik: tabana düşüş, iç içe geçme yok (en küçük boşluk)", minGap, 0);
            Check(std::fabs(y - (FloorHeight * Rc + 1.0)) < 1e-4 && w.GetDiagnostics().restingContacts == 1, "tabanda kalıcı temas (y = −5,4 m)", y, FloorHeight * Rc + 1.0);
        }
        {
            // Duvara bırakılan küre (sürtünmesiz) çanakta salınır: hiç içeri girmez, krater içinde kalır, enerji korunur.
            Scene s = craterScene(9.0, 3.0, SimulationMode::Physics);
            s.environment.restitution = 0.0;
            PhysicsWorld w;
            double minGap = 1e9, maxR = 0;
            for (int i = 0; i < 60 * 20; ++i)
            {
                w.Update(s, 1.0 / 60.0);
                minGap = std::min(minGap, gapOf(s));
                const auto& p = s.Entities()[1].rigidBody->simPosition;
                if (i > 120) maxR = std::max(maxR, std::hypot(p[0], p[2]));
            }
            Check(minGap > -1e-6, "fizik: duvarda kayma, iç içe geçme yok", minGap, 0);
            Check(maxR < Rc, "küre krater içinde kalır", maxR, Rc);
        }
        {
            Scene s = craterScene(0.0, 0.0, SimulationMode::Game);
            PhysicsWorld w;
            for (int i = 0; i < 60 * 12; ++i) w.Update(s, 1.0 / 60.0);
            const double y = s.Entities()[1].rigidBody->simPosition[1];
            Check(std::fabs(y - (FloorHeight * Rc + 1.0)) < 0.05, "oyun modu: tabanda durur", y, FloorHeight * Rc + 1.0);
        }
        // Serileştirme gidiş-dönüş
        {
            Scene s = craterScene(0.0, 0.0, SimulationMode::Physics);
            s.Entities()[0].collider->craters.push_back(CraterFeature{ { 0.6, 0.8, 0.0 }, 123.456 });
            Scene t;
            std::string error;
            const bool ok = SceneSerializer::FromText(t, SceneSerializer::ToText(s), &error);
            const auto& c = t.Entities()[0].collider->craters;
            Check(ok && c.size() == 2 && c[1].radius == 123.456 && c[1].direction[0] == 0.6, "kraterler serileştirmede korunur");
        }
        // Ay Görevi sahnesi: kraterler, arazi ağı ve nesnelerin zemine oturması
        {
            Scene s;
            NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::MoonLanding);
            const Entity* moon = nullptr; const Entity* surface = nullptr; const Entity* pad = nullptr;
            for (const Entity& e : s.Entities())
            {
                if (e.name == "Ay") moon = &e;
                if (e.name == "Ay yüzeyi") surface = &e;
                if (e.name == "İniş pisti") pad = &e;
            }
            Check(moon && moon->collider->craters.size() >= 150, "Ay çarpıştırıcısında kraterler", moon ? double(moon->collider->craters.size()) : 0, 162);
            Check(surface && surface->meshRenderer->mesh == "planet:Ay", "yüzey mesh'i planet:Ay (bütün küre, LOD)");
            const Shape moonShape = MakeShape(*moon->collider, R);
            const double centerDepth = -moon->transform.position.y;   // R + h₀
            std::printf("    hmax = %.1f m, hmin = %.1f m, en büyük etki = %.0f m\n", moonShape.maxHeight, moonShape.minHeight, moonShape.maxReach);
            double worstPlace = 0;
            for (const Entity& e : s.Entities())
            {
                if (!e.meshRenderer || e.meshRenderer->mesh.find("model:") != 0 || e.rigidBody) continue;
                if (e.name == "Kaya") continue;   // kayalar 0,2 ölçek kadar gömülü
                if (e.celestial) continue;        // yörüngedeki cisimler (ISS) yüzeyde değil
                const double p[3] = { e.transform.position.x, e.transform.position.y + centerDepth, e.transform.position.z };
                const double l = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
                const double u[3] = { p[0] / l, p[1] / l, p[2] / l };
                worstPlace = std::max(worstPlace, std::fabs(l - R - Height(moonShape, u)));
            }
            Check(worstPlace < 0.05, "modeller arazi yüzeyine oturur (float konum)", worstPlace, 0);
            (void)pad;
            // Öbekli LOD ağı: iniş noktasındaki ince öbek (düzey 16, ~1,3 m hücre) ve bütün bir küp yüzü (düzey 0).
            // Izgara köşeleri çarpışma yüzeyinde olmalı (float göreli merkez duyarlığında); hata ölçüsü pozitif.
            auto chunkCheck = [&](double s0, double t0, double size, double tolerance, const char* label) {
                double c[3], error = 0;
                const auto m = NebulaApp::PlanetRenderer::BuildChunkMesh(*moon->collider, R, 2, s0, t0, size, c, &error);
                const int V = NebulaApp::PlanetRenderer::GridCells + 1;
                double worst = 0;
                for (int i = 0; i < V * V; ++i)
                {
                    const float* v = &m.vertices[size_t(i) * 13];
                    const double p[3] = { c[0] + v[0], c[1] + v[1], c[2] + v[2] };
                    const double l = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]);
                    const double u[3] = { p[0] / l, p[1] / l, p[2] / l };
                    worst = std::max(worst, std::fabs(l - R - Height(moonShape, u)));
                }
                std::printf("    %s: %zu köşe, %zu üçgen, ε = %.3g m, en büyük sapma %.3g m\n", label, m.vertices.size() / 13, m.indices.size() / 3, error, worst);
                Check(m.vertices.size() / 13 == size_t(V * V + 4 * V) && worst < tolerance && error > 0, label, worst, tolerance);
            };
            const double fine = 2.0 / 65536.0;
            chunkCheck(-0.5 * fine, -0.5 * fine, fine, 0.01, "LOD öbeği (düzey 16) köşeleri yüzeyde");
            chunkCheck(-1.0, -1.0, 2.0, 0.5, "LOD kök öbeği (küp yüzü) köşeleri yüzeyde");
            // Bütün yüzler, düzey 3 (8 × 8 öbek): sayılar sonlu, normaller birim, dikişte komşu öbek kenarları aynı noktada.
            {
                size_t bad = 0, chunks = 0; double worstSeam = 0;
                const int Vn = NebulaApp::PlanetRenderer::GridCells + 1;
                for (int f = 0; f < 6; ++f)
                    for (int j = 0; j < 8; ++j)
                        for (int i = 0; i < 8; ++i)
                        {
                            double c[3];
                            const double sz = 0.25;
                            const auto m = NebulaApp::PlanetRenderer::BuildChunkMesh(*moon->collider, R, f, -1.0 + i * sz, -1.0 + j * sz, sz, c);
                            ++chunks;
                            for (size_t k = 0; k < m.vertices.size(); k += 13)
                            {
                                const float* v = &m.vertices[k];
                                bool ok = true;
                                for (int vi = 0; vi < 13; ++vi) ok = ok && std::isfinite(v[vi]);
                                const double nl = std::sqrt(double(v[3]) * v[3] + double(v[4]) * v[4] + double(v[5]) * v[5]);
                                if (!ok || std::fabs(nl - 1.0) > 1e-3) ++bad;
                            }
                            if (i + 1 < 8)
                            {
                                double c2[3];
                                const auto m2 = NebulaApp::PlanetRenderer::BuildChunkMesh(*moon->collider, R, f, -1.0 + (i + 1) * sz, -1.0 + j * sz, sz, c2);
                                for (int r = 0; r < Vn; ++r)
                                {
                                    const float* a = &m.vertices[size_t(r * Vn + Vn - 1) * 13];
                                    const float* b = &m2.vertices[size_t(r * Vn) * 13];
                                    const double d = std::sqrt(std::pow(c[0] + a[0] - c2[0] - b[0], 2) + std::pow(c[1] + a[1] - c2[1] - b[1], 2) + std::pow(c[2] + a[2] - c2[2] - b[2], 2));
                                    worstSeam = std::max(worstSeam, d);
                                }
                            }
                        }
                std::printf("    düzey 3: %zu öbek, sorunlu köşe %zu, komşu kenar farkı en çok %.3g m\n", chunks, bad, worstSeam);
                {
                    // Öbek kurma süresi (tek iş parçacığı): iniş bölgesinde ince öbekler (kraterler yoğun).
                    const auto t0 = std::chrono::steady_clock::now();
                    double c[3];
                    for (int k = 0; k < 20; ++k) NebulaApp::PlanetRenderer::BuildChunkMesh(*moon->collider, R, 2, -0.0001 + k * 1e-5, -0.0001, 1e-5, c);
                    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 20.0;
                    std::printf("    öbek kurma süresi: %.2f ms (iniş bölgesi, tek çekirdek)\n", ms);
                }
                Check(bad == 0, "LOD öbeklerinde sayılar sonlu, normaller birim", double(bad), 0);
                Check(worstSeam < 0.1, "komşu öbek kenarları çakışık", worstSeam, 0.1);
            }
        }
    }


    std::printf("[11] Gök cisimleri (efemeris, JD 2461523,5, 67° G 44,5° B) ve gelgit çerçevesi\n");
    {
        Scene s;
        NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::MoonLanding);
        // Python ön hesabı (ephem.py, aynı formüller bağımsız yazıldı): Ay merkezinden yön, yerel az/yükseklik (derece)
        // Python (ephem.py + Ay için presesyon düzeltmesi −1,397°·T, search2.py ile aynı), 67° G 44,5° B; az kuzeyden doğuya.
        struct WantTol { const char* name; double az, el, tol; };
        const WantTol want[] = { { "Güneş", 321.229, 16.716, 0.05 }, { "Dünya", 45.529, 14.365, 0.05 }, { "Merkür", 320.036, 16.899, 0.05 },
            { "Venüs", 293.192, 9.905, 0.05 }, { "Mars", 70.878, 5.750, 0.05 }, { "Jüpiter", 64.389, 9.331, 0.05 },
            { "Satürn", 303.285, 14.011, 0.05 }, { "Uranüs", 348.828, 21.222, 0.05 }, { "Neptün", 289.219, 8.160, 0.05 } };
        double R = 1737400.0;   // Ay merkezinin orijine uzaklığı (R + h₀)
        for (const Entity& x : s.Entities()) if (x.name == "Ay") R = -x.transform.position.y;
        int markers = 0;
        for (const Entity& e : s.Entities()) if (e.marker && e.marker->bodyRadius > 0) ++markers;
        Check(markers == 9, "9 gök cismi (Güneş, Dünya, 7 gezegen) işaretli", markers, 9);
        for (const WantTol& w : want)
        {
            const Entity* e = nullptr;
            for (const Entity& x : s.Entities()) if (x.name == w.name) e = &x;
            if (!e) { Check(false, (std::string("cisim yok: ") + w.name).c_str()); continue; }
            const double d[3] = { e->transform.position.x, e->transform.position.y + R, e->transform.position.z };
            const double l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
            double az = std::atan2(d[0], -d[2]) * 180.0 / 3.14159265358979323846; if (az < 0) az += 360.0;   // kuzey −Z
            const double el = std::asin(d[1] / l) * 180.0 / 3.14159265358979323846;
            const double daz = std::remainder(az - w.az, 360.0) * std::cos(el * 3.14159265358979323846 / 180.0);
            std::printf("    %-8s az %7.3f° yük %6.3f°  uzaklık %.4g m  (Python %7.3f° / %6.3f°)\n", w.name, az, el, l, w.az, w.el);
            Check(std::fabs(daz) < w.tol && std::fabs(el - w.el) < w.tol, (std::string(w.name) + ": yön Python ön hesabıyla uyumlu").c_str(), std::hypot(daz, el - w.el), 0.0);
            Check(e->rigidBody && e->rigidBody->kinematic && e->rigidBody->mutualGravity && !e->collider, (std::string(w.name) + ": kütleli kinematik, çarpıştırıcısız").c_str());
        }
        // Model yönelimi: Dünya modelinde Ay'ın altındaki nokta. Beklenen enlem = Ay'ın yer merkezli dik açıklığı,
        // boylam = α_Ay − W_Dünya (IAU: asal meridyen açısı). Model: +Y kutup, boylam 0 +X, 90° D −Z.
        {
            const Entity* earth = nullptr;
            for (const Entity& x : s.Entities()) if (x.name == "Dünya") earth = &x;
            double eq[3];
            Ephemeris::MoonCentric(Ephemeris::Body::Earth, 2461523.5, eq);
            const double l = std::sqrt(eq[0] * eq[0] + eq[1] * eq[1] + eq[2] * eq[2]);
            const double toMoon[3] = { -eq[0] / l, -eq[1] / l, -eq[2] / l };
            const double Deg = 3.14159265358979323846 / 180.0;
            const double dec = std::asin(toMoon[2]) / Deg, ra = std::atan2(toMoon[1], toMoon[0]) / Deg;
            const Ephemeris::BodyInfo& info = Ephemeris::Info(Ephemeris::Body::Earth);
            const double W = info.w0 + info.wRate * (2461523.5 - Ephemeris::JulianDateJ2000);
            const double wantLon = std::remainder(ra - W, 360.0);
            // Sahnedeki Ay yönü (Dünya'dan Ay merkezine), modele: M⁻¹ = Mᵀ, M = Rz(γ) Ry(β) Rx(α)
            const double v[3] = { -earth->transform.position.x, -R - earth->transform.position.y, -earth->transform.position.z };
            const double a = earth->transform.rotationDeg.x * Deg, b = earth->transform.rotationDeg.y * Deg, gamma = earth->transform.rotationDeg.z * Deg;
            const double ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b), cg = std::cos(gamma), sg = std::sin(gamma);
            const double M[3][3] = { { cg * cb, cg * sb * sa - sg * ca, cg * sb * ca + sg * sa },
                                     { sg * cb, sg * sb * sa + cg * ca, sg * sb * ca - cg * sa },
                                     { -sb, cb * sa, cb * ca } };
            double m[3] = { 0, 0, 0 };
            for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) m[i] += M[j][i] * v[j];
            const double ml = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
            const double lat = std::asin(m[1] / ml) / Deg, lon = std::atan2(-m[2], m[0]) / Deg;
            std::printf("    Dünya modelinde Ay altı nokta: enlem %.3f° boylam %.3f°  (beklenen %.3f° / %.3f°)\n", lat, lon, dec, wantLon);
            Check(std::fabs(lat - dec) < 0.02 && std::fabs(std::remainder(lon - wantLon, 360.0)) < 0.05, "gezegen modeli yönelimi (IAU kutup + W)",
                std::hypot(lat - dec, std::remainder(lon - wantLon, 360.0)), 0.0);
        }
        Check(s.environment.gravityFrame == "Ay", "Ay merkezli serbest düşen çerçeve");
        // Işık yönü = Güneş cismi yönü
        {
            const Entity* sun = nullptr;
            for (const Entity& x : s.Entities()) if (x.name == "Güneş") sun = &x;
            const double el = s.environment.sunElevationDeg, az = s.environment.sunAzimuthDeg;
            // Motor kuralı: +Z'den +X'e → coğrafi A = 180° − az
            Check(sun && std::fabs(el - 16.716) < 0.05 && std::fabs(std::remainder(180.0 - az - 321.229, 360.0)) < 0.05, "güneş ışığı yönü efemeristen (coğrafi az)", 180.0 - az, 321.229);
        }
        // Serileştirme: işaretler, çerçeve, yörünge düzlemi
        {
            Scene t;
            std::string err;
            const std::string text = SceneSerializer::ToText(s);
            const bool ok = SceneSerializer::FromText(t, text, &err);
            int m2 = 0; bool same = true;
            for (const Entity& e : t.Entities())
                if (e.marker)
                {
                    ++m2;
                    const Entity* o = nullptr;
                    for (const Entity& x : s.Entities()) if (x.name == e.name) o = &x;
                    same = same && o && o->marker && o->marker->label == e.marker->label && std::fabs(o->marker->bodyRadius - e.marker->bodyRadius) < 1e-6 * o->marker->bodyRadius + 1e-9;
                    same = same && o->celestial.has_value() == e.celestial.has_value();
                    if (e.celestial)
                        same = same && o->celestial->body == e.celestial->body && o->celestial->parent == e.celestial->parent &&
                            o->celestial->semiMajorAxis == e.celestial->semiMajorAxis && o->celestial->inclinationDeg == e.celestial->inclinationDeg &&
                            o->celestial->raanDeg == e.celestial->raanDeg && o->celestial->meanAnomalyDeg == e.celestial->meanAnomalyDeg;
                }
            same = same && t.environment.celestialFrame && t.environment.epochJd == s.environment.epochJd &&
                t.environment.siteLatitudeDeg == s.environment.siteLatitudeDeg && t.environment.siteLongitudeDeg == s.environment.siteLongitudeDeg;
            const double* n0 = s.environment.orbitPlaneNormal; const double* n1 = t.environment.orbitPlaneNormal;
            Check(ok && m2 == 12 && same && t.environment.gravityFrame == "Ay" && std::fabs(n0[0] - n1[0]) + std::fabs(n0[1] - n1[1]) + std::fabs(n0[2] - n1[2]) < 1e-9,
                "işaret/gök çerçevesi/gök cismi serileştirme gidiş-dönüşü (12 işaret: 9 cisim + pist + ISS + Orion)", m2, 12);
        }
        // Gelgit çerçevesi (Curtis §10.10): Ay merkezli çerçevede a = a_Ay + GM_D[(x_D − x)/|x_D − x|³ − (x_D − x_Ay)/|x_D − x_Ay|³].
        auto fall = [&](bool earth, bool frame, double out[3]) {
            Scene g;
            g.environment.mode = SimulationMode::Physics;
            g.environment.gravity[1] = 0.0;
            g.environment.mutualGravity = true;
            if (frame) g.environment.gravityFrame = "Ay";
            Entity& moon = g.CreateEntity("Ay");
            moon.transform.position = { 0.0f, float(-R), 0.0f };
            moon.rigidBody = RigidBodyComponent{};
            moon.rigidBody->mass = 4.9028e12 / Scene::GravitationalConstant;
            moon.rigidBody->kinematic = true; moon.rigidBody->useGravity = false; moon.rigidBody->mutualGravity = true;
            if (earth)
            {
                Entity& d = g.CreateEntity("Dünya");
                d.transform.position = { 384400000.0f, 0.0f, 0.0f };
                d.rigidBody = RigidBodyComponent{};
                d.rigidBody->mass = 3.986004418e14 / Scene::GravitationalConstant;
                d.rigidBody->kinematic = true; d.rigidBody->useGravity = false; d.rigidBody->mutualGravity = true;
            }
            Entity& b = g.CreateEntity("Modül");
            b.transform.position = { 0.0f, 1000.0f, 0.0f };
            b.rigidBody = RigidBodyComponent{};
            b.rigidBody->mass = 2500; b.rigidBody->useGravity = false; b.rigidBody->mutualGravity = true;
            const EntityId id = b.id;
            PhysicsWorld w;
            for (int i = 0; i < 600; ++i) w.Update(g, 1.0 / 60.0);
            for (int k = 0; k < 3; ++k) out[k] = g.Find(id)->rigidBody->simPosition[k];
        };
        double a[3], b[3], c[3];
        fall(true, true, a); fall(false, false, b); fall(true, false, c);
        // Beklenen fark (10 s, ivme düşüş boyunca yaklaşık sabit: düşüş 81 m ≪ uzaklıklar): ½ a_gelgit t², ortalama yükseklikte.
        const double GMe = 3.986004418e14, D = 384400000.0, y = 1000.0 - 40.0;
        auto tidal = [&](int k) {
            const double p[3] = { 0, y, 0 }, e[3] = { D, 0, 0 }, m[3] = { 0, -R, 0 };
            double ep[3], em[3];
            for (int j = 0; j < 3; ++j) { ep[j] = e[j] - p[j]; em[j] = e[j] - m[j]; }
            const double lp = std::sqrt(ep[0] * ep[0] + ep[1] * ep[1] + ep[2] * ep[2]), lm = std::sqrt(em[0] * em[0] + em[1] * em[1] + em[2] * em[2]);
            return GMe * (ep[k] / (lp * lp * lp) - em[k] / (lm * lm * lm));
        };
        const double wantY = 0.5 * tidal(1) * 100.0, wantX = 0.5 * tidal(0) * 100.0, direct = 0.5 * GMe / (D * D) * 100.0;
        std::printf("    gelgit: Δy %.4e m (beklenen %.4e), Δx %.3e m (beklenen %.3e); çerçevesiz Δx %.4f m (doğrudan çekim %.4f)\n",
            a[1] - b[1], wantY, a[0] - b[0], wantX, c[0] - b[0], direct);
        Check(std::fabs((a[1] - b[1]) - wantY) < 0.03 * std::fabs(wantY), "gelgit ivmesi dikey bileşeni (±%3)", a[1] - b[1], wantY);
        Check(std::fabs((a[0] - b[0]) - wantX) < 0.05 * std::fabs(wantX) + 1e-8, "gelgit ivmesi yatay bileşeni", a[0] - b[0], wantX);
        Check(std::fabs((c[0] - b[0]) - direct) < 0.01 * direct, "çerçevesiz: Dünya'nın doğrudan çekimi (çerçeve bunu kaldırır)", c[0] - b[0], direct);
    }

    std::printf("[5] Ay Görevi betiği (DLL) başsız çalışma\n");
    {
        const std::filesystem::path work = argv[1];
        std::filesystem::current_path(work);
        CompileResult r = ScriptCompiler::Compile("Scripts");
        Check(r.success, ("betikler derlendi (API " + std::to_string(NEBULA_SCRIPT_API_VERSION) + ")").c_str());
        if (!r.success) { for (auto& m : r.messages) std::printf("    %s\n", m.text.c_str()); std::printf("%s\n", r.output.c_str()); return 1; }
        ScriptSystem scripts;
        std::string err;
        Check(scripts.LoadModule(r.dllPath, &err) && scripts.HasClass("AyModulu"), "AyModulu sınıfı yüklendi");
        Check(scripts.HasClass("AydanOrion") && scripts.HasClass("OrionBulusma") && scripts.HasClass("OriondanAy"),
            "senaryo sınıfları yüklendi (AydanOrion, OrionBulusma, OriondanAy)");

        auto run = [&](bool pilot, std::string& message, bool& success, double& seconds) {
            Scene s;
            NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::MoonLanding);
            NebulaApp::SceneRuntime rt;
            rt.Reset();
            const EntityId lander = [&] { for (auto& e : s.Entities()) if (e.name == "Ay modülü") return e.id; return InvalidEntity; }();
            const double dt = 1.0 / 60.0;
            for (int i = 0; i < 60 * 300 && !rt.gameplay.Ended(); ++i)
            {
                NebulaApp::FrameInput in;
                if (pilot)
                {
                    const Entity& e = *s.Find(lander);
                    const double* v = e.rigidBody->velocity;
                    const double alt = e.transform.position.y - 1.5;   // Ay eğriliği 100 m içinde < 3 mm
                    // Basit otomatik pilot: hedef iniş hızı irtifayla orantılı; yanal hız piste uzaklıkla orantılı.
                    const double wantVy = -std::fmax(0.8, std::fmin(8.0, alt * 0.12));
                    if (v[1] < wantVy) in.keys.down[0x20] = true;
                    const double dx = -8.0 - e.transform.position.x, dz = -70.0 - e.transform.position.z;
                    const double wantVx = std::fmax(-4.0, std::fmin(4.0, dx * 0.15)), wantVz = std::fmax(-4.0, std::fmin(4.0, dz * 0.15));
                    if (v[0] > wantVx + 0.1) in.keys.down['A'] = true;
                    if (v[0] < wantVx - 0.1) in.keys.down['D'] = true;
                    if (v[2] > wantVz + 0.1) in.keys.down['W'] = true;
                    if (v[2] < wantVz - 0.1) in.keys.down['S'] = true;
                }
                rt.Update(s, in, float(dt), &scripts);
            }
            scripts.StopAll(&s);
            message = rt.gameplay.State().message;
            success = rt.gameplay.State().finished;
            seconds = rt.gameplay.State().time;
            return rt.gameplay.Ended();
        };
        std::string msg; bool ok = false; double sec = 0;
        const bool ended1 = run(false, msg, ok, sec);
        std::printf("    motorsuz: %s (%.1f s)\n", msg.c_str(), sec);
        Check(ended1 && !ok && msg.find("Sert iniş") != std::string::npos, "motorsuz düşüş kazayla biter");
        const bool ended2 = run(true, msg, ok, sec);
        std::printf("    otomatik pilot: %s (%.1f s)\n", msg.c_str(), sec);
        Check(ended2 && ok, "otomatik pilotla yumuşak iniş kazanır");
        for (const ScriptLogEntry& l : scripts.Log()) if (l.error) std::printf("    betik hatası: %s\n", l.text.c_str());
        // Yönelim: yalnız yaw (Q) 1 s basılı, sonra bırak; SAS dönmeyi durdurur.
        {
            Scene s;
            NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::MoonLanding);
            NebulaApp::SceneRuntime rt;
            rt.Reset();
            EntityId lander = InvalidEntity;
            for (auto& e : s.Entities()) if (e.name == "Ay modülü") lander = e.id;
            float yawAfterPress = 0, yawEnd = 0, yawLate = 0;
            for (int i = 0; i < 240; ++i)
            {
                NebulaApp::FrameInput in;
                if (i < 60) in.keys.down['Q'] = true;
                rt.Update(s, in, 1.0f / 60.0f, &scripts);
                if (i == 59) yawAfterPress = s.Find(lander)->transform.rotationDeg.y;
                if (i == 209) yawLate = s.Find(lander)->transform.rotationDeg.y;
            }
            yawEnd = s.Find(lander)->transform.rotationDeg.y;
            const Entity& e = *s.Find(lander);
            std::printf("    Q 1 s: dönüş (%.2f, %.2f, %.2f)°, 3 s sonra yaw %.2f°\n", e.transform.rotationDeg.x, yawAfterPress, e.transform.rotationDeg.z, yawEnd);
            // α = τ/I = 1424 / (2600 · 1,125) = 0,487 rad/s² → 1 s'de ½ α t² ≈ 13,9°
            const double alpha = 2.0 * 445.0 * 1.6 / ((2150.0 + 450.0) * 1.125) * 57.29578;
            Check(std::fabs(yawAfterPress - 0.5 * alpha) < 0.6, "yaw ivmesi τ/I", yawAfterPress, 0.5 * alpha);
            // Bırakınca motorun SAS'ı (PilotAssist, ω_d = 0): önce doymuş frenleme (α sabit), |ω| < α τ olunca hız döngüsünün
            // sönümü (τ = 0,25 s), sonra yönelim tutulur. Sürekli tork ile (ω0² − ωs²) / 2α + ωs τ ≈ 0,53 α derece daha döner.
            // RCS darbe modülasyonunda (PWPF) kuyruk darbelerle ve komutun biraz altında doluluk oranıyla sönümlenir: frenleme
            // tam torkla frenlemeden (ω0² / 2α) kısa olamaz, sürekli torkla olandan en çok 2° uzun.
            const double w0 = alpha, wSat = alpha * 0.25;   // °/s
            const double coast = (w0 * w0 - wSat * wSat) / (2.0 * alpha) + wSat * 0.25;
            const double brake = yawEnd - yawAfterPress;
            Check(brake >= w0 * w0 / (2.0 * alpha) && brake < coast + 2.0, "SAS frenleme açısı (doyum + darbeli sönüm)", brake, coast);
            Check(std::fabs(yawEnd - yawLate) < 0.5 && std::fabs(e.transform.rotationDeg.x) < 0.01 && std::fabs(e.transform.rotationDeg.z) < 0.01,
                "dönme durdu, diğer eksenler sabit", yawEnd - yawLate, 0.0);
            scripts.StopAll(&s);
        }
        // RCS alevleri: yörüngede (OrionRendezvous) W / S / A / D / R / F basılıyken yanan alevlerin egzoz yönleri. Kuvvet
        // −egzoz; toplamı komut edilen öteleme yönünde olmalı (gövde ekseninde: x sağ, y burun, z geri).
        for (const auto& [key, want] : std::vector<std::pair<int, std::array<double, 3>>>{ { 'W', { 0, 0, -1 } }, { 'S', { 0, 0, 1 } },
                 { 'A', { -1, 0, 0 } }, { 'D', { 1, 0, 0 } }, { 'R', { 0, 1, 0 } }, { 'F', { 0, -1, 0 } } })
        {
            Scene s;
            NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::OrionRendezvous);
            NebulaApp::SceneRuntime rt;
            rt.Reset();
            EntityId lander = InvalidEntity;
            for (auto& e : s.Entities()) if (e.name == "Ay modülü") lander = e.id;
            for (int i = 0; i < 90; ++i)
            {
                NebulaApp::FrameInput in;
                if (i >= 30) in.keys.down[key] = true;
                rt.Update(s, in, 1.0f / 60.0f, &scripts);
            }
            double Rb[9];
            RotationMatrix(s.Find(lander)->transform, Rb);
            double force[3] = { 0, 0, 0 };
            int lit = 0, vertical = 0;
            for (const Entity& e : s.Entities())
            {
                if (!e.thruster || e.thruster->vehicle != "Ay modülü" || e.thruster->group != 0 || !e.meshRenderer || !e.meshRenderer->visible) continue;
                double Rj[9];
                RotationMatrix(e.transform, Rj);
                const double exhaust[3] = { Rj[1], Rj[4], Rj[7] };   // koninin +Y ekseni = egzoz
                // gövdeye: Rbᵀ
                const double bx = Rb[0] * exhaust[0] + Rb[3] * exhaust[1] + Rb[6] * exhaust[2];
                const double by = Rb[1] * exhaust[0] + Rb[4] * exhaust[1] + Rb[7] * exhaust[2];
                const double bz = Rb[2] * exhaust[0] + Rb[5] * exhaust[1] + Rb[8] * exhaust[2];
                force[0] -= bx; force[1] -= by; force[2] -= bz;
                ++lit;
                if (std::fabs(by) > 0.9) ++vertical;
            }
            const double fl = std::sqrt(force[0] * force[0] + force[1] * force[1] + force[2] * force[2]);
            const double cosine = fl > 0 ? (force[0] * want[0] + force[1] * want[1] + force[2] * want[2]) / fl : -1.0;
            std::printf("    %c: %d alev (%d dikey), gövdede kuvvet yönü (%.2f, %.2f, %.2f)\n", char(key), lit, vertical,
                fl > 0 ? force[0] / fl : 0.0, fl > 0 ? force[1] / fl : 0.0, fl > 0 ? force[2] / fl : 0.0);
            Check(lit > 0 && cosine > 0.999, (std::string("RCS ") + char(key) + ": alevlerin kuvveti komut yönünde (cos)").c_str(), cosine, 0.999);
            // Yatay öteleme (W/S/A/D) yalnız teğet nozullarla: dikey jet yanmaz (tork referansı itici düzleminde).
            if (key != 'R' && key != 'F') Check(vertical == 0, (std::string("RCS ") + char(key) + ": dikey jet yanmaz").c_str(), vertical, 0);
            scripts.StopAll(&s);
        }
        // SAS yörüngede RCS'yi sürekli yakmaz: yörünge çerçevesi dönerken bile darbe modülasyonu (PWPF) ve yönelim tutma
        // ile iticiler seyrek darbelerle çalışır (eskiden her karede %1 düzeyde yanıyordu; gece pozlamasında parlama).
        for (const auto preset : { NebulaApp::ScenePreset::IssToMoon, NebulaApp::ScenePreset::OrionRendezvous })
        {
            Scene s;
            NebulaApp::BuildScenePreset(s, preset);
            NebulaApp::SceneRuntime rt;
            rt.Reset();
            int litFrames = 0, frames = 0;
            for (int i = 0; i < 60 * 30; ++i)
            {
                NebulaApp::FrameInput in;
                rt.Update(s, in, 1.0f / 60.0f, &scripts);
                if (i < 60 * 10) continue;   // ilk 10 s: başlangıç dönmesi sönümlenir
                bool lit = false;
                for (const Entity& e : s.Entities())
                    lit = lit || (e.thruster && e.thruster->group == 0 && e.meshRenderer && e.meshRenderer->visible);
                litFrames += lit ? 1 : 0;
                ++frames;
            }
            const double fraction = double(litFrames) / frames;
            std::printf("    %s: RCS alevi görünen kare oranı %.3f (%d / %d)\n", preset == NebulaApp::ScenePreset::IssToMoon ? "ISS" : "Orion",
                fraction, litFrames, frames);
            Check(fraction < 0.1, "SAS bekleyişte RCS seyrek darbe (alevli kare oranı)", fraction, 0.1);
            scripts.StopAll(&s);
        }
        // Kamera: takip modunda betik yönü uygular; oyuncu fareyle döndürünce (serbest) yön/eğim korunur; C takibe döndürür.
        {
            Scene s;
            NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::MoonLanding);
            NebulaApp::SceneRuntime rt;
            rt.Reset();
            NebulaApp::OrbitCamera cam;
            auto frame = [&](bool pressC) {
                NebulaApp::FrameInput in;
                if (pressC) { in.keys.pressed['C'] = true; in.keys.down['C'] = true; }
                in.keys.down['E'] = true;                     // modül dönsün: takip yönü değişir
                rt.Update(s, in, 1.0f / 60.0f, &scripts);
                NebulaApp::SceneRuntime::FollowCamera(s, cam, 1.0f / 60.0f, &rt.gameplay);
            };
            for (int i = 0; i < 30; ++i) frame(false);
            const float chaseYaw = cam.yawDeg;
            const bool chaseOk = !rt.gameplay.State().cameraFree && std::fabs(chaseYaw) > 0.5f && cam.distance == 18.0f;
            // Oyuncu fareyle döndürür (PlayerMain/EditorMain: sürükleme → SetCameraFree(true) + yaw değişimi)
            rt.gameplay.SetCameraFree(true);
            cam.yawDeg = 123.0f; cam.pitchDeg = 33.0f;
            for (int i = 0; i < 30; ++i) frame(false);
            const bool freeOk = cam.yawDeg == 123.0f && cam.pitchDeg == 33.0f;
            frame(true);                                       // C: takibe dön
            for (int i = 0; i < 5; ++i) frame(false);
            const bool backOk = !rt.gameplay.State().cameraFree && std::fabs(cam.yawDeg - 123.0f) > 1.0f;
            std::printf("    takip yaw %.1f°, serbest %.1f°/%.1f°, C sonrası %.1f° (serbest=%d)\n", chaseYaw, 123.0f, 33.0f, cam.yawDeg, int(rt.gameplay.State().cameraFree));
            Check(chaseOk && freeOk && backOk, "kamera: takip ↔ serbest geçişi (fare serbest, C takip)");
            scripts.StopAll(&s);
        }
        // Geliştirici modu: sonsuz yakıt ve alan sınırı yok (tam itki 90 s → 1500 m'nin üstüne çıkar, görev bitmez).
        {
            auto climb = [&](bool developer, double& mass, double& height, bool& ended) {
                Scene s;
                NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::MoonLanding);
                NebulaApp::SceneRuntime rt;
                rt.Reset();
                scripts.SetDeveloperMode(developer);
                EntityId lander = InvalidEntity;
                for (auto& e : s.Entities()) if (e.name == "Ay modülü") lander = e.id;
                for (int i = 0; i < 60 * 90 && !rt.gameplay.Ended(); ++i)
                {
                    NebulaApp::FrameInput in;
                    in.keys.down[0x20] = true;
                    rt.Update(s, in, 1.0f / 60.0f, &scripts);
                }
                mass = s.Find(lander)->rigidBody->mass;
                height = s.Find(lander)->transform.position.y;
                ended = rt.gameplay.Ended();
                scripts.StopAll(&s);
                scripts.SetDeveloperMode(false);
            };
            double m0 = 0, h0 = 0, m1 = 0, h1 = 0; bool e0 = false, e1 = false;
            climb(false, m0, h0, e0);
            climb(true, m1, h1, e1);
            std::printf("    normal: kütle %.0f kg, y %.0f m, bitti=%d;  geliştirici: kütle %.0f kg, y %.0f m, bitti=%d\n", m0, h0, int(e0), m1, h1, int(e1));
            Check(e0, "normal modda yakıt biter / alan dışı görev biter");
            Check(!e1 && h1 > 1500.0 && std::fabs(m1 - m0) > 1.0, "geliştirici modu: sonsuz yakıt, 1500 m üstünde görev sürer");
        }

    }
    std::printf("[12] Gerçek topoğrafya (LRO LOLA 16 ppd, bikübik) ve Ay Görevi yüzeyi\n");
    {
        std::string err;
        const auto map = ReliefMap::Get("Assets/Moon/ay_yukseklik_16ppd.png", 1727400.0, 0.5, &err);
        Check(map != nullptr, ("harita yüklendi " + err).c_str());
        if (map)
        {
            Check(map->Width() == 5760 && map->Height() == 2880, "5760 × 2880 (16 piksel/derece)", map->Width(), 5760);
            const double Deg = 3.14159265358979323846 / 180.0;
            // Python (PIL, en yakın piksel) 67° G 44,5° B: −2337 m; bikübik değer komşu piksellerle aynı mertebede.
            const double h = map->RadiusAt(-67.0 * Deg, -44.5 * Deg) - 1737400.0;
            std::printf("    iniş noktası yüksekliği %.1f m (Python en yakın piksel −2337 m)\n", h);
            Check(std::fabs(h + 2337.0) < 40.0, "iniş noktası yüksekliği LOLA ile uyumlu", h, -2337.0);
            // Bilinen yerler (LOLA): Tycho merkez tepesi çevresi ve Mare Imbrium düzlüğü arasında ~ km farklar; burada en
            // büyük ve en küçük yarıçap aralığı Ay için bilinen −9,1 … +10,8 km'yi kapsamalı.
            Check(map->MinRadius() - 1737400.0 < -9000.0 && map->MaxRadius() - 1737400.0 > 10600.0, "harita sınırları (−9 … +10,7 km) kapsanır",
                map->MinRadius() - 1737400.0, map->MaxRadius() - 1737400.0);
            // Analitik türev = sonlu fark (C¹ bikübik): birkaç rastgele nokta.
            double worst = 0.0;
            uint64_t seed = 12345;
            auto rnd = [&]() { seed = seed * 6364136223846793005ull + 1442695040888963407ull; return double(seed >> 11) / double(1ull << 53); };
            for (int i = 0; i < 200; ++i)
            {
                const double la = (rnd() * 170.0 - 85.0) * Deg, lo = (rnd() * 360.0 - 180.0) * Deg, e = 1e-7;
                double dLat = 0, dLon = 0;
                map->RadiusAt(la, lo, &dLat, &dLon);
                const double fLat = (map->RadiusAt(la + e, lo) - map->RadiusAt(la - e, lo)) / (2 * e);
                const double fLon = (map->RadiusAt(la, lo + e) - map->RadiusAt(la, lo - e)) / (2 * e);
                worst = std::max({ worst, std::fabs(dLat - fLat) / (1.0 + std::fabs(fLat)), std::fabs(dLon - fLon) / (1.0 + std::fabs(fLon)) });
            }
            Check(worst < 1e-4, "bikübik türev analitik = sonlu fark", worst, 0.0);
            // Süreklilik: boylam dikişi (±180°) ve kutup ötesi.
            const double a = map->RadiusAt(10.0 * Deg, 179.999999 * Deg), b = map->RadiusAt(10.0 * Deg, -179.999999 * Deg);
            Check(std::fabs(a - b) < 0.05, "boylam dikişinde sürekli", a - b, 0.0);
            const double p1 = map->RadiusAt(89.999999 * Deg, 20.0 * Deg), p2 = map->RadiusAt(89.999999 * Deg, -160.0 * Deg);
            Check(std::fabs(p1 - p2) < 0.5, "kutupta sürekli (karşı boylam)", p1 - p2, 0.0);
        }
        // Ay Görevi: Ay merkezi (0, −(R + h₀), 0), orijinde yüzey; şeklin eğimi sonlu farkla tutarlı; pist yüzeyde.
        Scene s;
        NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::MoonLanding);
        const Entity* moon = nullptr;
        for (const Entity& x : s.Entities()) if (x.name == "Ay") moon = &x;
        Check(moon && moon->collider && !moon->collider->reliefMap.empty(), "Ay çarpıştırıcısında topoğrafya var");
        if (moon && moon->collider)
        {
            const CraterTerrain::Shape shape = CraterTerrain::MakeShape(*moon->collider, 1737400.0);
            const double up[3] = { 0, 1, 0 };
            const double h0 = CraterTerrain::Height(shape, up);
            const double Rc = -moon->transform.position.y;
            std::printf("    h₀ = %.2f m, merkez %.2f m aşağıda, hmin %.0f hmax %.0f m\n", h0, Rc, shape.minHeight, shape.maxHeight);
            Check(std::fabs(Rc - (1737400.0 + h0)) < 1e-6, "orijin yüzeyde: merkez R + h₀ aşağıda", Rc - 1737400.0, h0);
            // Eğim (yerel çerçevede, yay uzunluğu başına) = sonlu fark: iniş bölgesinde ve uzakta.
            double worst = 0.0;
            const double dirs[][3] = { { 0.0, 1.0, 0.0 }, { 0.3, 0.9, -0.2 }, { -0.7, 0.1, 0.7 }, { 0.001, 1.0, -0.00004 }, { 0.2, -0.95, 0.1 } };
            for (const auto& d0 : dirs)
            {
                double u[3] = { d0[0], d0[1], d0[2] };
                const double l = std::sqrt(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
                for (double& v : u) v /= l;
                double grad[3];
                CraterTerrain::Height(shape, u, grad);
                // İki teğet yönde sonlu fark (açı e, yay R e).
                double t1[3] = { -u[2], 0.0, u[0] };
                if (std::hypot(t1[0], t1[2]) < 1e-6) { t1[0] = 1; t1[1] = 0; t1[2] = 0; }
                const double lt = std::sqrt(t1[0] * t1[0] + t1[1] * t1[1] + t1[2] * t1[2]);
                for (double& v : t1) v /= lt;
                const double t2[3] = { u[1] * t1[2] - u[2] * t1[1], u[2] * t1[0] - u[0] * t1[2], u[0] * t1[1] - u[1] * t1[0] };
                for (const double* t : { static_cast<const double*>(t1), t2 })
                {
                    const double e = 1e-7;
                    double p[3], m[3];
                    for (int k = 0; k < 3; ++k) { p[k] = u[k] + e * t[k]; m[k] = u[k] - e * t[k]; }
                    const double lp = std::sqrt(p[0] * p[0] + p[1] * p[1] + p[2] * p[2]), lm = std::sqrt(m[0] * m[0] + m[1] * m[1] + m[2] * m[2]);
                    for (int k = 0; k < 3; ++k) { p[k] /= lp; m[k] /= lm; }
                    const double fd = (CraterTerrain::Height(shape, p) - CraterTerrain::Height(shape, m)) / (2.0 * e * 1737400.0);
                    const double an = grad[0] * t[0] + grad[1] * t[1] + grad[2] * t[2];
                    worst = std::max(worst, std::fabs(fd - an) / (1e-3 + std::fabs(fd)));
                }
            }
            Check(worst < 1e-3, "yükseklik eğimi (topoğrafya + kraterler) = sonlu fark", worst, 0.0);
            // İniş bölgesi neredeyse düz: 200 m çevrede kot farkı küçük (LOLA tabanı; kraterler dışında).
            double lo = 1e9, hi = -1e9;
            for (int i = 0; i < 16; ++i)
            {
                const double a = i * 2.0 * 3.14159265358979323846 / 16.0, arc = 200.0 / Rc;
                const double u[3] = { std::sin(arc) * std::cos(a), std::cos(arc), std::sin(arc) * std::sin(a) };
                CraterTerrain::Shape dem = shape;
                const std::vector<CraterFeature> none;
                dem.craters = &none;
                const double hd = CraterTerrain::Height(dem, u) - h0;
                lo = std::min(lo, hd); hi = std::max(hi, hd);
            }
            std::printf("    200 m çevrede topoğrafya kot farkı %.2f … %.2f m\n", lo, hi);
            Check(hi - lo < 3.0, "iniş bölgesi düz (200 m'de < 3 m kot farkı)", hi - lo, 3.0);
            // Pist yüzeyde (model tabanı arazi yüksekliğinde, ±0,5 m).
            const Entity* pad = nullptr;
            for (const Entity& x : s.Entities()) if (x.name == "İniş pisti") pad = &x;
            if (pad)
            {
                const Nebula::Math::DVec3 rel = pad->transform.position - moon->transform.position;
                const double rl = Nebula::Math::Length(rel);
                const double u[3] = { rel.x / rl, rel.y / rl, rel.z / rl };
                const double surface = 1737400.0 + CraterTerrain::Height(shape, u);
                Check(std::fabs(rl - surface) < 0.5, "pist arazi yüzeyinde", rl - surface, 0.0);
            }
        }
    }

    std::printf("[13] Öbek normal haritası (kutu süzgeçli ortalama normaller) ve yarım duyarlık\n");
    {
        // a) FloatToHalf, donanım F16C dönüşümüyle (VCVTPS2PH, en yakına-çifte) bit bit aynı: her 61. float + her yarım
        //    değerin kendisi, iki komşu yarımın tam ortası (eşitlik kuralı) ve ortanın bir ulp altı/üstü.
        auto hw = [](float f) { return uint16_t(_mm_cvtsi128_si32(_mm_cvtps_ph(_mm_set_ss(f), 0)) & 0xFFFF); };
        auto toF = [](uint16_t h) { return _mm_cvtss_f32(_mm_cvtph_ps(_mm_cvtsi32_si128(h))); };
        uint64_t tested = 0, wrong = 0;
        auto test = [&](float f) {
            ++tested;
            const uint16_t a = Nebula::FloatToHalf(f), b = hw(f);
            const bool nanBoth = std::isnan(f) && (a & 0x7C00) == 0x7C00 && (a & 0x3FF) && (b & 0x7C00) == 0x7C00 && (b & 0x3FF);
            if (a != b && !nanBoth) ++wrong;
        };
        for (uint64_t x = 0; x <= 0xFFFFFFFFull; x += 61) { float f; const uint32_t u = uint32_t(x); std::memcpy(&f, &u, 4); test(f); }
        for (uint32_t h = 0; h < 0x7C00; ++h)
            for (uint32_t sgn : { 0u, 0x8000u })
            {
                const float lo = toF(uint16_t(h | sgn)), hi = toF(uint16_t((h + 1) | sgn));
                const float mid = float((double(lo) + double(hi)) * 0.5);
                test(lo); test(mid); test(std::nextafter(mid, 0.0f)); test(std::nextafter(mid, 1e30f * (sgn ? -1.0f : 1.0f)));
            }
        std::printf("    %llu değer denendi, %llu farklı\n", (unsigned long long)tested, (unsigned long long)wrong);
        Check(wrong == 0, "FloatToHalf == donanım F16C (en yakına-çifte)", double(wrong), 0);

        Scene s;
        NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::MoonLanding);
        const Entity* moon = nullptr;
        for (const Entity& e : s.Entities()) if (e.name == "Ay") moon = &e;
        const double R = 1737400.0;
        const CraterTerrain::Shape shape = CraterTerrain::MakeShape(*moon->collider, R);
        using PR = NebulaApp::PlanetRenderer;
        const int T = PR::NormalTexels, N = PR::GridCells, V = N + 1;
        // Bağımsız yeniden hesap: yüz 2 (n = +Y, a = +Z, b = +X), tanjant eşlemesi; teksel = S × S alt örnek ortalaması.
        auto dir = [](double s0, double t0, double out[3]) {
            const double ts = std::tan(0.25 * 3.14159265358979323846 * s0), tt = std::tan(0.25 * 3.14159265358979323846 * t0);
            const double v[3] = { tt, 1.0, ts };
            const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            for (int k = 0; k < 3; ++k) out[k] = v[k] / l;
        };
        auto texelRef = [&](double s0, double t0, double size, int a, int b, double out[3]) {
            const double texel = size / (T - 1);
            out[0] = out[1] = out[2] = 0;
            for (int q = 0; q < PR::NormalSamples; ++q)
                for (int p = 0; p < PR::NormalSamples; ++p)
                {
                    double u[3], g[3], n[3];
                    dir(s0 + texel * (a + (p + 0.5) / PR::NormalSamples - 0.5), t0 + texel * (b + (q + 0.5) / PR::NormalSamples - 0.5), u);
                    const double h = CraterTerrain::Height(shape, u, g);
                    CraterTerrain::SurfaceNormal(shape, u, h, g, n);
                    for (int k = 0; k < 3; ++k) out[k] += n[k] / (PR::NormalSamples * PR::NormalSamples);
                }
        };
        auto check = [&](double s0, double t0, double size, const char* label) {
            double c[3];
            std::vector<float> nm;
            const auto t0c = std::chrono::steady_clock::now();
            const auto m = PR::BuildChunkMesh(*moon->collider, R, 2, s0, t0, size, c, nullptr, &nm);
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0c).count();
            size_t bad = 0; double minLen = 2, sumLen = 0, worstRef = 0;
            for (size_t k = 0; k + 2 < nm.size(); k += 3)
            {
                const double l = std::sqrt(double(nm[k]) * nm[k] + double(nm[k + 1]) * nm[k + 1] + double(nm[k + 2]) * nm[k + 2]);
                if (!std::isfinite(l) || l <= 0.0 || l > 1.0 + 1e-6) ++bad;
                minLen = std::min(minLen, l); sumLen += l;
            }
            for (int a : { 0, 1, 37, 64, 126, 127 })
                for (int b : { 0, 5, 63, 127 })
                {
                    double r[3]; texelRef(s0, t0, size, a, b, r);
                    const float* g = &nm[(size_t(b) * T + a) * 3];
                    worstRef = std::max(worstRef, std::sqrt(std::pow(g[0] - r[0], 2) + std::pow(g[1] - r[1], 2) + std::pow(g[2] - r[2], 2)));
                }
            // İkinci doku koordinatı: ızgara köşesi (0,0) → 0,5/T, (N,N) → 1 − 0,5/T.
            const float* v0 = &m.vertices[0];
            const float* vN = &m.vertices[size_t(V * V - 1) * 13];
            const double uvErr = std::max({ std::fabs(v0[8] - 0.5 / T), std::fabs(v0[9] - 0.5 / T), std::fabs(vN[8] - (1 - 0.5 / T)), std::fabs(vN[9] - (1 - 0.5 / T)) });
            std::printf("    %s: %d² teksel, |n̄| en küçük %.4f ortalama %.5f, bağımsız hesaba fark %.2g, UV1 hatası %.2g, kurma %.1f ms\n",
                label, T, minLen, sumLen / (nm.size() / 3), worstRef, uvErr, ms);
            Check(nm.size() == size_t(T) * T * 3 && bad == 0, (std::string(label) + ": normaller sonlu, 0 < |n̄| ≤ 1").c_str(), double(bad), 0);
            Check(worstRef < 1e-6, (std::string(label) + ": teksel = alt örnek normallerinin ortalaması").c_str(), worstRef, 1e-6);
            Check(uvErr < 1e-7, (std::string(label) + ": UV1 teksel merkezlerini öbek kenarına oturtur").c_str(), uvErr, 1e-7);
            return std::make_pair(minLen, nm);
        };
        const double fine = 2.0 / 65536.0;
        check(-0.5 * fine, -0.5 * fine, fine, "düzey 16 (iniş yeri)");
        // Düzey 9 (~6,6 km öbek, teksel ~52 m): kraterlerin sırtları teksel içinde kalır → |n̄| belirgin biçimde < 1.
        const double l9 = 2.0 / 512.0;
        auto [minLen9, nmA] = check(-0.5 * l9, -0.5 * l9, l9, "düzey 9");
        Check(minLen9 < 0.99, "alt teksel ayrıntı ortalamanın boyunu kısaltır (pürüzlülüğe çevrilir)", minLen9, 0.99);
        // Komşu öbek (s yönünde): kenar teksel sütunları aynı noktaları örnekler.
        double c2[3]; std::vector<float> nmB;
        PR::BuildChunkMesh(*moon->collider, R, 2, 0.5 * l9, -0.5 * l9, l9, c2, nullptr, &nmB);
        double seam = 0;
        for (int b = 0; b < T; ++b)
            for (int k = 0; k < 3; ++k)
                seam = std::max(seam, double(std::fabs(nmA[(size_t(b) * T + T - 1) * 3 + k] - nmB[(size_t(b) * T) * 3 + k])));
        std::printf("    komşu öbek kenar tekselleri farkı en çok %.2g\n", seam);
        Check(seam < 1e-6, "komşu öbeklerin kenar tekselleri aynı", seam, 1e-6);
    }

    std::printf("[14] Geomorph (Ulrich 2002 §5): morph farkının ucu ebeveyn yüzeyi, katsayı sınırları\n");
    {
        using PR = NebulaApp::PlanetRenderer;
        Scene s;
        NebulaApp::BuildScenePreset(s, NebulaApp::ScenePreset::MoonLanding);
        const Entity* moon = nullptr;
        for (const Entity& e : s.Entities()) if (e.name == "Ay") moon = &e;
        const double R = 1737400.0;
        const int N = PR::GridCells, V = N + 1, F = Nebula::Geometry::LitVertexChunkFloats, T = PR::NormalTexels;
        Check(F == 13, "öbek köşesi 13 float (konum, normal, UV, UV1, morph)");
        // Ebeveyn: düzey 9 öbeği (iniş yeri); dört çocuğun m = 1 şekli ebeveynin üçgen yüzeyiyle çakışmalı.
        const double size = 2.0 / 512.0, s0 = -0.5 * size, t0 = -0.5 * size;
        double pc[3];
        const auto parent = PR::BuildChunkMesh(*moon->collider, R, 2, s0, t0, size, pc);
        auto P = [&](int i, int j, int k) { return pc[k] + double(parent.vertices[(size_t(j) * V + i) * F + k]); };
        double worst = 0, worstEven = 0, worstUV = 0; size_t odd = 0;
        for (int q = 0; q < 4; ++q)
        {
            const int qx = q & 1, qy = q >> 1;
            double cc[3];
            const auto child = PR::BuildChunkMesh(*moon->collider, R, 2, s0 + qx * size * 0.5, t0 + qy * size * 0.5, size * 0.5, cc);
            for (int j = 0; j < V; ++j)
                for (int i = 0; i < V; ++i)
                {
                    const float* v = &child.vertices[(size_t(j) * V + i) * F];
                    // Ebeveyn ızgarasında konum (yarım adımlar): pi = qx·N/2 + i/2.
                    const int a = qx * N / 2 + i / 2, b = qy * N / 2 + j / 2;   // i, j tekse sol/alt komşu
                    double want[3];
                    for (int k = 0; k < 3; ++k)
                    {
                        if (!(i & 1) && !(j & 1)) want[k] = P(a, b, k);
                        else if ((i & 1) && (j & 1)) want[k] = 0.5 * (P(a, b, k) + P(a + 1, b + 1, k));
                        else if (i & 1) want[k] = 0.5 * (P(a, b, k) + P(a + 1, b, k));
                        else want[k] = 0.5 * (P(a, b, k) + P(a, b + 1, k));
                    }
                    double d2 = 0, e2 = 0;
                    for (int k = 0; k < 3; ++k)
                    {
                        const double got = cc[k] + double(v[k]) + double(v[10 + k]);
                        d2 += (got - want[k]) * (got - want[k]);
                        if (!(i & 1) && !(j & 1)) e2 += double(v[10 + k]) * v[10 + k];
                    }
                    worst = std::max(worst, std::sqrt(d2));
                    worstEven = std::max(worstEven, std::sqrt(e2));
                    if ((i & 1) || (j & 1)) ++odd;
                    // Gölgelendiricideki ebeveyn UV dönüşümü: çift köşede ebeveyn köşesinin UV1'ine eşit olmalı.
                    if (!(i & 1) && !(j & 1))
                    {
                        const float* pv = &parent.vertices[(size_t(b) * V + a) * F];
                        for (int k = 0; k < 2; ++k)
                        {
                            const double fr = (double(v[8 + k]) * T - 0.5) / (T - 1.0);
                            const double up = (0.5 + ((k ? qy : qx) + fr) * 0.5 * (T - 1.0)) / T;
                            worstUV = std::max(worstUV, std::fabs(up - double(pv[8 + k])));
                        }
                    }
                }
        }
        std::printf("    4 çocuk × %d köşe: m = 1 şekli ebeveyn yüzeyinden en çok %.3g m; çift köşelerin farkı en çok %.3g m; ebeveyn UV farkı %.2g\n",
            V * V, worst, worstEven, worstUV);
        Check(worst < 5e-3, "m = 1: çocuk köşeleri ebeveynin üçgen yüzeyinde (float RTC duyarlığı)", worst, 5e-3);
        Check(worstEven < 5e-3, "çift dizinli köşelerin morph farkı 0", worstEven, 5e-3);
        Check(worstUV < 1e-6, "ebeveyn normal haritası UV dönüşümü ebeveyn köşesine oturur", worstUV, 1e-6);
        // Etek köşeleri kenar köşesinin farkını taşır.
        double cc[3];
        const auto child = PR::BuildChunkMesh(*moon->collider, R, 2, s0, t0, size * 0.5, cc);
        double skirtDiff = 0;
        for (int i = 0; i < V; ++i)
            for (int k = 0; k < 3; ++k)
                skirtDiff = std::max(skirtDiff, double(std::fabs(child.vertices[size_t(i) * F + 10 + k] - child.vertices[(size_t(V) * V + i) * F + 10 + k])));
        Check(skirtDiff == 0, "etek köşesi kenar köşesiyle aynı farkla iner", skirtDiff, 0);
        // Katsayı: görünme anında 1, öbek bölünürken 0, arada doğrusal; tekdüze olmayan hatada 0.
        Check(PR::MorphFactor(1000, 1000, 400) == 1.0, "m: öbek göründüğü anda (d_ebeveyn = D_ebeveyn) 1");
        Check(PR::MorphFactor(400, 1000, 400) == 0.0 && PR::MorphFactor(300, 1000, 400) == 0.0, "m: öbek bölünürken (d ≤ D_öbek) 0");
        Check(std::fabs(PR::MorphFactor(700, 1000, 400) - 0.5) < 1e-12, "m: arada doğrusal");
        Check(PR::MorphFactor(500, 400, 600) == 0.0, "m: D_öbek ≥ D_ebeveyn ise 0");
    }

    std::printf("\nSonuç: %s (%d hata)\n", failures ? "BAŞARISIZ" : "TAMAM", failures);
    return failures ? 1 : 0;
}
}

NEBULA_TEST_LEGACY(moon, "Ay Görevi: fizik, arazi, yıldızlar, serileştirme, betikler (Visual Studio gerekir)", Run, true)

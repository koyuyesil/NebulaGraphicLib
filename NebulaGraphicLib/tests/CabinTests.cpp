// NebulaTests (cabin): gezilebilir kabin (Vehicle/CabinWalk), kabin ışıkları (Effects/CabinLights), kabin ekranları (UI/DisplayCanvas,
// CabinDisplays), saydam malzemenin içe aktarımı ve ISS savunması sahnelerindeki yerleşimin model ölçüleriyle tutarlılığı.
#include "TestRegistry.h"
#include "Engine/Assets/ModelImporter.h"
#include "Engine/Control/ControlChannel.h"
#include "Engine/Effects/CabinLights.h"
#include "Engine/Gameplay/GameplaySystem.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Vehicle/CabinWalk.h"
#include "Runtime/Input/VehicleInputMap.h"
#include "Runtime/UI/CabinDisplays.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace
{
    using namespace Nebula;
    int failures = 0;
    void Check(bool ok, const char* what, double measured = 0, double limit = 0)
    {
        std::printf("  %s: %s  (ölçülen %.4g, sınır %.4g)\n", ok ? "tamam" : "BAŞARISIZ", what, measured, limit);
        if (!ok) ++failures;
    }

    CabinComponent TestCabin()
    {
        CabinComponent c;
        c.floor = -1.0f; c.eyeHeight = 1.6f;
        CabinSeat a, b;
        a.name = "Kaptan"; a.eye[2] = 3.0f; a.stand[1] = 2.0f;
        b.name = "Kanepe"; b.eye[0] = -0.8f; b.yawDeg = -90.0f; b.stand[0] = -0.2f;
        c.seats = { a, b };
        c.areas = { { { -0.5f, -0.5f }, { 0.5f, 1.4f } }, { { -0.2f, 1.2f }, { 0.2f, 2.2f } } };
        return c;
    }

    void WalkTests()
    {
        std::printf("[1] Çerçeve ve yürüme\n");
        CockpitComponent ck;
        ck.forward[0] = 0; ck.forward[1] = 1; ck.forward[2] = 0; ck.up[0] = 0; ck.up[1] = 0; ck.up[2] = -1;
        const float cabin[3] = { 1.0f, 2.0f, 3.0f };
        float body[3];
        CabinWalk::ToBody(ck, cabin, body);
        Check(std::fabs(body[0] + 1) + std::fabs(body[1] - 3) + std::fabs(body[2] + 2) < 1e-6, "sağ → −X, yukarı → −Z, ileri → +Y");
        ck.up[1] = 1; ck.up[2] = 0;   // ileriye koşut yukarı: yine dik, birim çerçeve
        float r[3], u[3], f[3];
        CabinWalk::Axes(ck, r, u, f);
        const float ortho = std::fabs(r[0] * u[0] + r[1] * u[1] + r[2] * u[2]) + std::fabs(u[0] * f[0] + u[1] * f[1] + u[2] * f[2]) +
            std::fabs(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] - 1);
        Check(ortho < 1e-5, "bozuk yukarı yönünde çerçeve dik kalır", ortho, 1e-5);

        CabinComponent c = TestCabin();
        VehicleCommand none, use, go;
        use.cabinUse = true;
        const float h = 1.0f / 60.0f;
        CabinWalk::Update(c, none, h);
        Check(c.seat == 0, "başlangıç kaptan koltuğu", c.seat, 0);
        Check(CabinWalk::Update(c, use, h) && c.seat == -1, "K: ayağa kalkar", c.seat, -1);
        for (int i = 0; i < 120; ++i) CabinWalk::Update(c, none, h);
        Check(std::fabs(c.eye[1] - 0.6f) < 1e-3, "ayakta göz = zemin + göz yüksekliği (m)", c.eye[1], 0.6);
        // Çapraz ve aşırı girdi: hız sınırı aşılmaz, dar geçitte duvar boyunca kayar, alanın dışına çıkmaz.
        go.cabinMove[0] = 5.0f; go.cabinMove[1] = -5.0f;
        bool inside = true;
        float fastest = 0.0f;
        for (int i = 0; i < 600; ++i)
        {
            CabinWalk::Update(c, go, i % 7 ? h : 0.3f);
            inside = inside && CabinWalk::Walkable(c, c.position[0], c.position[1]);
            fastest = std::max(fastest, std::hypot(c.velocity[0], c.velocity[1]));
        }
        Check(inside, "hep yürünebilir alanda kalır");
        Check(fastest <= CabinWalk::WalkSpeed + 1e-4f, "yürüme hızı sınırı (m/s)", fastest, CabinWalk::WalkSpeed);
        Check(c.position[0] > 0.45f && c.position[1] < -0.45f, "geçitten kayarak uzak köşeye ulaşır (ileri, m)", c.position[1], -0.45);
        VehicleCommand left;
        left.cabinMove[0] = -1.0f;
        while (c.position[0] > -0.2f) { left.cabinMove[1] = c.position[1] < 0.0f ? 1.0f : 0.0f; CabinWalk::Update(c, left, h); }
        Check(CabinWalk::SeatInReach(c) == 1, "kanepe uzanma mesafesinde", CabinWalk::SeatInReach(c), 1);
        CabinWalk::Update(c, use, h);
        Check(c.seat == 1, "K: kanepeye oturur", c.seat, 1);
        CabinWalk::ReturnToPilot(c);
        Check(c.seat == 0, "dış görünümde kaptan koltuğuna döner", c.seat, 0);
        VehicleCommand light;
        light.cabinLights = 2;
        for (int i = 0; i < 4; ++i) CabinWalk::Update(c, light, h);
        Check(c.lightMode == 0, "ışık kipi dört adımda başa döner", c.lightMode, 0);
        CabinComponent empty;
        CabinWalk::Update(empty, use, h);
        Check(empty.seat == -1, "koltuksuz, alansız kabin çökmeden çalışır");
    }

    void InputTests()
    {
        std::printf("[2] Girdi ve komut kanalı\n");
        ScriptInputState keys{};
        keys.down[0x57] = true;   // W
        const VehicleCommand ahead = NebulaApp::VehicleInputMap::ReadCabin(keys, 0.0f), left = NebulaApp::VehicleInputMap::ReadCabin(keys, 90.0f);
        Check(std::fabs(ahead.cabinMove[1] - 1) + std::fabs(ahead.cabinMove[0]) < 1e-5, "W: burna doğru");
        Check(std::fabs(left.cabinMove[0] + 1) + std::fabs(left.cabinMove[1]) < 1e-5, "baş 90° solda, W: sola");
        Check(ahead.throttle == 0.0f && ahead.rotate[0] == 0.0f && !ahead.fire, "gezerken uçuş tuşları aracı sürmez");
        ControlChannel channel;
        VehicleCommand script, human;
        script.cabinMove[1] = 0.5f;
        script.cabinUse = true; script.cabinLights = 11;
        channel.SetController(ControlSource::Script);
        channel.Submit(ControlSource::Script, script);
        channel.Submit(ControlSource::Human, human);
        VehicleCommand out = channel.Resolve();
        Check(out.cabinUse && out.cabinLights == 11 && out.cabinMove[1] == 0.5f, "betik kabini yönetir");
        out = channel.Resolve();
        Check(!out.cabinUse && out.cabinLights == -1, "ayrık istek bir kez geçer");
    }

    void LightTests()
    {
        std::printf("[3] Işıklar\n");
        float rgb[3];
        CabinLights::HsvToRgb(1.0 / 3.0, 1.0, 1.0, rgb);
        Check(std::fabs(rgb[0]) + std::fabs(rgb[1] - 1) + std::fabs(rgb[2]) < 1e-5, "h = 1/3 yeşil");
        CabinLights::HsvToRgb(-0.25, 0.0, 0.5, rgb);
        Check(std::fabs(rgb[0] - 0.5f) + std::fabs(rgb[1] - 0.5f) + std::fabs(rgb[2] - 0.5f) < 1e-5, "doygunluk 0 gri");
        Scene s;
        const EntityId ship = s.CreateEntity("Gemi").id;
        s.Find(ship)->cabin = CabinComponent{};
        Entity& l = s.CreateEntity("Şerit");
        const EntityId strip = l.id;
        l.light = LightComponent{};
        l.light->cyclePeriod = 6.0f;
        l.meshRenderer = MeshRendererComponent{};
        l.appendage = AppendageComponent{};
        l.appendage->parent = "Gemi";
        CabinLights::Update(s, 0.0);
        const float red = s.Find(strip)->light->color[0], green = s.Find(strip)->light->color[1];
        CabinLights::Update(s, 2.0);
        Check(red > green && s.Find(strip)->light->color[1] > s.Find(strip)->light->color[0], "renk üçte bir turda kırmızıdan yeşile");
        Check(s.Find(strip)->meshRenderer->material.emissive[1] == s.Find(strip)->light->color[1], "şerit ışığın rengiyle yayar");
        s.Find(ship)->cabin->lightMode = static_cast<int>(CabinLightMode::Off);
        CabinLights::Update(s, 2.0);
        Check(!s.Find(strip)->light->lit && s.Find(strip)->meshRenderer->material.emissive[1] == 0.0f, "kapalı kip söndürür");
        s.Find(ship)->active = false;
        CabinLights::Update(s, 2.0);
        Check(!s.Find(strip)->meshRenderer->visible, "araç yok olunca şerit çizilmez");
    }

    void DisplayTests()
    {
        std::printf("[4] Ekranlar\n");
        NebulaApp::DisplayFont font;
        NebulaApp::DisplayCanvas canvas(NebulaApp::CabinDisplays::Width, NebulaApp::CabinDisplays::Height, font);
        const NebulaApp::DisplayColor white{ 1, 1, 1, 1 };
        canvas.Clear({ 0, 0, 0, 1 });
        canvas.Rect(10.0f, 10.0f, 20.0f, 20.5f, white);
        auto px = [&](int x, int y) { return int(canvas.Pixels()[(size_t(y) * canvas.Width() + size_t(x)) * 4]); };
        Check(px(15, 15) == 255 && px(25, 15) == 0 && std::abs(px(15, 20) - 128) <= 1, "yarım örtülen piksel yarı parlak", px(15, 20), 128);
        // Tuval dışı, sonsuz ve sayı olmayan ölçüler: taşma yok.
        const float inf = INFINITY, nan = NAN;
        canvas.Rect(-1e30f, -1e30f, 1e30f, 5.0f, white);
        canvas.Line(-inf, 0, inf, 4, white);
        canvas.Disc(nan, nan, 5, white);
        canvas.Arc(600, 400, 1e6f, 0.0f, 0.5f, white, 4);
        canvas.Text(500, 310, 28, white, "ĞÜŞİÖÇ \xC4");   // sonda yarım UTF-8
        Check(true, "tuval dışı çizim güvenli");
        Scene s;
        Entity& e = s.CreateEntity("Gemi");
        const EntityId id = e.id;
        e.combat = CombatComponent{};
        e.cabin = CabinComponent{};
        e.rigidBody = RigidBodyComponent{};
        CombatComponent& c = *e.combat;
        c.hull = c.hullMax; c.energyMax = c.energy = 100.0;
        for (int i = 0; i < 12; ++i) c.weapons.push_back(WeaponSpec{});
        c.states.resize(3);   // durum listesi henüz kısa
        NebulaApp::CabinDisplayInput in;
        in.scene = &s; in.player = id; in.time = 12.5;
        for (int p = 0; p < NebulaApp::CabinDisplays::PageCount; ++p)
        {
            NebulaApp::CabinDisplays::Draw(canvas, p, in);
            size_t lit = 0;
            for (size_t i = 0; i < canvas.Pixels().size(); i += 4) lit += canvas.Pixels()[i + 1] > 100 ? 1u : 0u;
            Check(lit > 300, NebulaApp::CabinDisplays::PageName(p), double(lit), 300);
        }
        in.player = InvalidEntity;
        NebulaApp::CabinDisplays::Draw(canvas, 0, in);
        Check(true, "araçsız: sinyal yok sayfası");
    }

    void SceneTests()
    {
        std::printf("[5] Sahneler ve model\n");
        for (const char* path : { "Scenes/IssSavunma/IssSavunma.nscene", "Scenes/IssSavunma/Devriye.nscene", "Scenes/IssSavunma/SonsuzNobet.nscene" })
        {
            Scene s, again;
            std::string error;
            Check(SceneSerializer::Load(s, path, &error), path);
            const Entity* ship = nullptr;
            int strips = 0, lights = 0;
            for (const Entity& e : s.Entities())
            {
                if (e.name == "Muhafız") ship = &e;
                if (e.light && e.light->cyclePeriod > 0.0f) { ++strips; lights += e.light->intensity > 0.0f ? 1 : 0; }
            }
            if (!ship || !ship->cabin || !ship->cockpit) { Check(false, "Muhafız'ın kabini var"); continue; }
            Check(GameplaySystem::HasGameplay(s), "düzenleyici sahneyi oyun sayar (gösterge ve tuşlar)");
            const CabinComponent& c = *ship->cabin;
            Check(strips == 16 && lights == 5, "16 kabin ışığı, 5'i aydınlatır (8 nokta ışık sınırı)", strips, 16);
            bool stands = c.seats.size() == 3;
            for (const CabinSeat& seat : c.seats) stands = stands && CabinWalk::Walkable(c, seat.stand[0], seat.stand[1]);
            Check(stands, "her koltuğun basma noktası yürünebilir alanda");
            float eye[3];
            CabinWalk::ToBody(*ship->cockpit, c.seats[0].eye, eye);
            const float d = std::fabs(eye[0] - ship->cockpit->eye[0]) + std::fabs(eye[1] - ship->cockpit->eye[1]) + std::fabs(eye[2] - ship->cockpit->eye[2]);
            Check(d < 1e-5f, "kaptan koltuğunun gözü = kokpit gözü (m)", d, 1e-5);
            // Bütün koltuklardan bütün koltuklara yürünebilir: alanlar bağlantılı (0,05 m ızgarada taşırma).
            std::vector<int> seen(81 * 81, 0), stack;
            auto cell = [](float v, float o) { return static_cast<int>(std::lround((v - o) / 0.05f)); };
            auto visit = [&](int i, int j) {
                if (i < 0 || j < 0 || i >= 81 || j >= 81 || seen[size_t(j * 81 + i)] || !CabinWalk::Walkable(c, -2.0f + 0.05f * i, -1.0f + 0.05f * j)) return;
                seen[size_t(j * 81 + i)] = 1; stack.push_back(j * 81 + i);
            };
            visit(cell(c.seats[0].stand[0], -2.0f), cell(c.seats[0].stand[1], -1.0f));
            while (!stack.empty()) { const int k = stack.back(); stack.pop_back(); visit(k % 81 + 1, k / 81); visit(k % 81 - 1, k / 81); visit(k % 81, k / 81 + 1); visit(k % 81, k / 81 - 1); }
            bool reach = true;
            for (const CabinSeat& seat : c.seats) reach = reach && seen[size_t(cell(seat.stand[1], -1.0f) * 81 + cell(seat.stand[0], -2.0f))];
            Check(reach, "koltuklar arasında yol var");
            // Gidiş-dönüş
            const std::filesystem::path tmp = std::filesystem::temp_directory_path() / "nebula_cabin_test.nscene";
            const bool saved = SceneSerializer::Save(s, tmp.u8string(), &error) && SceneSerializer::Load(again, tmp.u8string(), &error);
            std::error_code ec;
            std::filesystem::remove(tmp, ec);
            const Entity* copy = saved ? again.Find(ship->id) : nullptr;
            Check(copy && copy->cabin && copy->cabin->seats.size() == c.seats.size() && copy->cabin->areas.size() == c.areas.size()
                && copy->cabin->seats[1].name == c.seats[1].name && copy->cabin->seats[1].yawDeg == c.seats[1].yawDeg, "serileştirme gidiş-dönüşü");
        }
        Geometry::PrimitiveData data;
        ModelInfo info;
        std::string error;
        const bool ok = ModelImporter::Import("Assets/Models/Araclar/Savas/muhafiz.glb", data, &info, &error);
        Check(ok, "model açılır");
        int glass = 0, displays = 0;
        for (const SurfaceMaterial& m : info.materials) { glass += m.blend && m.baseColor[3] < 0.5f ? 1 : 0; displays += m.emissiveMap.rfind("display:", 0) == 0 ? 1 : 0; }
        Check(glass == 3, "saydam malzemeler (dış cam, iç cam, kasa)", glass, 3);
        Check(displays == NebulaApp::CabinDisplays::PageCount, "her sayfanın ekranı var", displays, NebulaApp::CabinDisplays::PageCount);
        Check(info.warnings.empty(), info.warnings.empty() ? "uyarısız" : info.warnings[0].c_str());
    }

    int Run(int, char**)
    {
        failures = 0;
        WalkTests(); InputTests(); LightTests(); DisplayTests(); SceneTests();
        std::printf("\nSonuç: %s (%d hata)\n", failures == 0 ? "TAMAM" : "BAŞARISIZ", failures);
        return failures == 0 ? 0 : 1;
    }
}

NEBULA_TEST(cabin, "Gezilebilir kabin: yürüme, komut kanalı, RGB ışık, canlı ekran, cam malzemesi, sahne yerleşimi", Run, false)

// NebulaTests (cabin): gezilebilir kabin (Vehicle/CabinWalk), kabin ışıkları (Effects/CabinLights), kabin ekranları (UI/DisplayCanvas,
// CabinDisplays), saydam malzemenin içe aktarımı ve ISS savunması sahnelerindeki yerleşimin model ölçüleriyle tutarlılığı.
#include "TestRegistry.h"
#include "Engine/Assets/ModelImporter.h"
#include "Engine/Control/ControlChannel.h"
#include "Engine/Effects/CabinLights.h"
#include "Engine/Gameplay/GameplaySystem.h"
#include "Engine/Scene/SceneSerializer.h"
#include "Engine/Vehicle/CabinCrew.h"
#include "Engine/Vehicle/CabinWalk.h"
#include "Runtime/Input/VehicleInputMap.h"
#include "Runtime/UI/CabinDisplays.h"

#include <algorithm>
#include <chrono>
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
        // Oynanan oyunun sayfası her karede çizilir: her evre çizilir, süresi yazılır (sınama değil, makineye bağlı).
        const auto t0 = std::chrono::steady_clock::now();
        for (int p = 0; p < 70; ++p)
        {
            e.cabin->game.phase = static_cast<PaddleGame::Phase>(p % 7);
            NebulaApp::CabinDisplays::Draw(canvas, NebulaApp::CabinDisplays::GamePage, in);
        }
        std::printf("  oyun sayfası: %.2f ms\n", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count() / 70.0);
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
            // Giysi: iskeletin her parçasının bir varlığı ve açılan bir modeli var.
            std::vector<int> parts(static_cast<size_t>(BodyPart::Count), 0);
            for (const Entity& e : s.Entities())
                if (e.crewPart && e.crewPart->vehicle == ship->name && e.meshRenderer && std::filesystem::exists(e.meshRenderer->mesh.substr(6))) ++parts[static_cast<size_t>(e.crewPart->part)];
            Check(std::all_of(parts.begin(), parts.end(), [](int n) { return n == 1; }), "pilotun 16 giysi parçası");
            Check(c.seats[1].consoleFovDeg > 0.0f && c.roomMin[0] < c.roomMax[0], "kanepeden oyun oynanır, arkadan bakış kutusu var");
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
                && copy->cabin->seats[1].name == c.seats[1].name && copy->cabin->seats[1].yawDeg == c.seats[1].yawDeg
                && copy->cabin->seats[1].consoleFovDeg == c.seats[1].consoleFovDeg && copy->cabin->roomMax[2] == c.roomMax[2] && copy->cabin->roomCorner == c.roomCorner, "serileştirme gidiş-dönüşü");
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

    void GameTests()
    {
        std::printf("[6] Büyük ekrandaki oyun\n");
        using G = PaddleGame;
        const double h = 1.0 / 60.0;
        const auto step = [&](G& g, bool present, float move, bool button) { G::Input in; in.present = present; in.move = move; in.button = button; g.Update(in, h); return g.events; };
        G demo;
        bool inside = true;
        uint32_t seen = 0;
        for (int i = 0; i < 60 * 120; ++i)
        {
            seen |= step(demo, false, 0, false);
            inside = inside && demo.ball[1] >= 0.0f && demo.ball[1] <= 1.0f && demo.paddle[0] >= G::PaddleHalf - 1e-5f && demo.paddle[1] <= 1.0f - G::PaddleHalf + 1e-5f;
        }
        Check(demo.phase == G::Phase::Demo && inside && (seen & G::EventHit) && (seen & G::EventBounce), "boşken kendi kendine oynar, alanda kalır");
        // Öngörü: topun raket düzlemine vardığı yer, benzetimle aynı (duvar yansımalı).
        G aim;
        step(aim, false, 0, false);
        aim.wait = 0.0f; aim.ball[0] = 0.4f; aim.ball[1] = 0.5f; aim.velocity[0] = 0.6f; aim.velocity[1] = 1.3f;
        const float plane = G::Width - G::PaddleX - G::BallRadius, expected = aim.Intercept(plane);
        aim.paddle[1] = expected;
        while (!(step(aim, false, 0, false) & G::EventHit) && aim.ball[0] < plane) {}
        Check(std::fabs(aim.ball[1] - expected) < 0.03f, "varış öngörüsü benzetimle aynı", std::fabs(aim.ball[1] - expected), 0.03);

        // Topu izleyen oyuncu 1. düzeyi kazanır; hiç oynamayan kaybeder. Aynı girdi aynı oyunu verir.
        const auto play = [&](G& g, bool follow) {
            step(g, false, 0, false);
            step(g, true, 0, true);
            const bool ready = g.phase == G::Phase::Ready;
            step(g, true, 0, false);
            step(g, true, 0, true);
            uint32_t all = 0;
            for (int i = 0; i < 60 * 600 && g.phase != G::Phase::Won && g.phase != G::Phase::Lost; ++i)
            {
                const float goal = g.velocity[0] < 0.0f ? g.Intercept(G::PaddleX) + 0.08f * std::sin(0.7f * i) : 0.5f;
                all |= step(g, true, follow ? std::clamp((g.paddle[0] - goal) * 14.0f, -1.0f, 1.0f) : 0.0f, follow);
            }
            return ready ? all : 0u;
        };
        G a, b, idle;
        const uint32_t won = play(a, true);
        play(b, true); play(idle, false);
        Check(a.phase == G::Phase::Won && a.score[0] == G::WinScore && (won & G::EventSmash), "topu izleyen oyuncu kazanır, güçlü vuruş çalışır", a.score[0], G::WinScore);
        Check(a.ball[1] == b.ball[1] && a.bestRally == b.bestRally && a.score[1] == b.score[1], "aynı girdi aynı oyun");
        Check(idle.phase == G::Phase::Lost, "oynamayan kaybeder", idle.score[1], G::WinScore);
        step(a, true, 0, false); step(a, true, 0, true);
        Check(a.level == 2 && a.phase == G::Phase::Serve, "kazanınca sonraki düzey", a.level, 2);
        step(a, false, 0, false);
        const bool paused = a.phase == G::Phase::Paused;
        const float held = a.ball[0];
        for (int i = 0; i < 60; ++i) step(a, false, 0, false);
        const bool still = a.ball[0] == held;
        step(a, true, 0, false);
        Check(paused && still && a.phase == G::Phase::Serve && a.level == 2, "kalkınca duraklar, oturunca sürer");

        // Kabin: yalnız oyun koltuğunda, komut kanalından
        CabinComponent c = TestCabin();
        VehicleCommand pad;
        pad.cabinPad = 1.0f;
        CabinWalk::Update(c, VehicleCommand{}, 0.016f);
        c.seats[1].consoleFovDeg = 40.0f;
        CabinWalk::UpdateGame(c, pad, h);
        Check(!CabinWalk::AtConsole(c) && c.game.phase == G::Phase::Demo, "kaptan koltuğunda gösteri");
        c.seat = 1;
        CabinWalk::UpdateGame(c, pad, h);
        Check(CabinWalk::AtConsole(c) && c.game.phase == G::Phase::Ready, "kanepede oyuna hazır");
        ScriptInputState keys{};
        keys.down[0x57] = keys.down[0x20] = true;
        const VehicleCommand k = NebulaApp::VehicleInputMap::ReadCabin(keys, 0.0f, true);
        Check(k.cabinPad == 1.0f && k.cabinButton && !k.fire && k.cabinMove[1] == 0.0f, "W ve Boşluk oyuna gider, silaha gitmez");
        ControlChannel channel;
        channel.SetController(ControlSource::External);
        channel.Submit(ControlSource::External, k);
        const VehicleCommand out = channel.Resolve();
        Check(out.cabinPad == 1.0f && out.cabinButton, "dış yapay zekâ da oynayabilir");
    }

    void CrewTests()
    {
        std::printf("[7] Mürettebat iskeleti\n");
        namespace H = Humanoid;
        const auto length = [](const float a[3], const float b[3]) { return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2])); };
        const auto at = [](const H::Skeleton& s, BodyPart p) -> const H::Pose& { return s.part[static_cast<int>(p)]; };
        float bone = 0.0f, ortho = 0.0f, sink = 0.0f, slip = 0.0f, eye = 0.0f;
        for (int mode = 0; mode < 3; ++mode)
        {
            H::Input in;
            in.sit = 0.5f * mode;
            in.grip = 0.5f * mode;
            in.eyeHeight = mode == 0 ? 1.62f : mode == 1 ? 1.4f : 1.17f;
            in.travel[1] = mode == 0 ? 1.0f : 0.0f;
            H::Skeleton last;
            const float dt = 1.0f / 240.0f;
            for (int i = 0; i < 400; ++i)
            {
                H::Skeleton s;
                H::Solve(in, s);
                for (int side = 0; side < 2; ++side)
                {
                    const auto& thigh = s.part[static_cast<int>(BodyPart::ThighLeft) + side]; const auto& shin = s.part[static_cast<int>(BodyPart::ShinLeft) + side];
                    const auto& foot = s.part[static_cast<int>(BodyPart::FootLeft) + side]; const auto& upper = s.part[static_cast<int>(BodyPart::UpperArmLeft) + side];
                    const auto& fore = s.part[static_cast<int>(BodyPart::ForearmLeft) + side]; const auto& hand = s.part[static_cast<int>(BodyPart::HandLeft) + side];
                    bone = std::max({ bone, std::fabs(length(thigh.x, shin.x) - H::Thigh), std::fabs(length(shin.x, foot.x) - H::Shin),
                        std::fabs(length(upper.x, fore.x) - H::UpperArm), std::fabs(length(fore.x, hand.x) - H::Forearm) });
                    sink = std::max(sink, H::Ankle - foot.x[1]);
                    if (mode == 0 && i > 0)
                    {
                        // Basan ayak zeminde kaymaz: gövdeye göre hızı = −yürüme hızı.
                        const auto& before = last.part[static_cast<int>(BodyPart::FootLeft) + side];
                        const float u = in.phase + 0.5f * side, f = u - std::floor(u);
                        if (f > 0.02f && f < 0.58f) slip = std::max(slip, std::fabs((foot.x[2] - before.x[2]) / dt - CabinWalk::WalkSpeed));
                    }
                }
                for (const H::Pose& p : s.part)
                    for (int r = 0; r < 3; ++r)
                        for (int q = 0; q < 3; ++q)
                            ortho = std::max(ortho, std::fabs(p.R[r * 3] * p.R[q * 3] + p.R[r * 3 + 1] * p.R[q * 3 + 1] + p.R[r * 3 + 2] * p.R[q * 3 + 2] - (r == q ? 1.0f : 0.0f)));
                if (mode == 2) eye = std::max(eye, std::fabs(at(s, BodyPart::Head).x[1] + H::EyeAboveNeck - in.eyeHeight));
                last = s;
                in.phase = H::WalkCycle(in.phase, mode == 0 ? CabinWalk::WalkSpeed : 0.0f, CabinWalk::WalkSpeed, dt);
            }
        }
        {
            H::Input in;
            in.sit = 1.0f; in.eyeHeight = 1.25f;
            H::Skeleton s;
            H::Solve(in, s);
            const auto& t = at(s, BodyPart::ThighRight); const auto& a = at(s, BodyPart::HandRight);
            Check(t.R[0] > 0.8f && t.R[5] < -0.8f && a.R[0] > 0.5f, "otururken uyluğun önü yukarı, sağ taraf sağda", t.R[5], -0.8);
        }
        Check(bone < 1e-4f, "kemik boyları değişmez (m)", bone, 1e-4);
        Check(ortho < 1e-4f, "dönüşler dik", ortho, 1e-4);
        Check(sink < 1e-3f, "ayak zemine batmaz (m)", sink, 1e-3);
        Check(slip < 0.05f, "basan ayak kaymaz (m/s)", slip, 0.05);
        Check(eye < 0.02f, "otururken göz koltuğun gözünde (m)", eye, 0.02);

        Scene s;
        const EntityId ship = s.CreateEntity("Gemi").id;
        s.Find(ship)->cabin = TestCabin();
        s.Find(ship)->cockpit = CockpitComponent{};
        s.Find(ship)->transform.position = { 1000.0, 2000.0, -500.0 };
        s.Find(ship)->transform.rotationDeg = { 20.0f, 30.0f, 40.0f };
        const EntityId head = s.CreateEntity("Baş").id;
        s.Find(head)->crewPart = CrewPartComponent{ "Gemi", BodyPart::Head };
        s.Find(head)->meshRenderer = MeshRendererComponent{};
        CabinCrew::Update(s, 0.016f);
        const auto& p = s.Find(head)->transform.position;
        const auto& q = s.Find(ship)->transform.position;
        const double d = std::sqrt((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) + (p.z - q.z) * (p.z - q.z));
        Check(d > 2.8 && d < 3.1, "baş kaptan koltuğunda, araçla birlikte (m)", d, 3.0);
        s.Find(ship)->cabin->headHidden = true;
        CabinCrew::Update(s, 0.016f);
        Check(!s.Find(head)->meshRenderer->visible, "birinci şahısta miğfer çizilmez");
        s.Find(ship)->active = false; s.Find(ship)->cabin->headHidden = false;
        CabinCrew::Update(s, 0.016f);
        Check(!s.Find(head)->meshRenderer->visible, "araç yok olunca karakter de kalkar");

        CabinComponent c = TestCabin();
        for (int k = 0; k < 3; ++k) { c.roomMin[k] = -1.0f; c.roomMax[k] = 1.0f; }
        const float from[3] = { 0, 0, 0.5f }, back[3] = { 0, 0, 1 }, out[3] = { 0, 0, 2 };
        Check(std::fabs(CabinWalk::CameraReach(c, from, back, 2.0f) - 0.5f) < 1e-6f && CabinWalk::CameraReach(c, out, back, 2.0f) == 0.0f, "arkadan bakan kamera duvardan çıkmaz");
        c.roomCorner = 1.2f;
        const float up[3] = { 0.70710678f, 0.70710678f, 0 }, reach = CabinWalk::CameraReach(c, from, up, 5.0f);
        Check(std::fabs(reach * 1.41421356f - 1.2f) < 1e-5f, "eğik köşede durur (m)", reach, 0.8485);
    }

    int Run(int, char**)
    {
        failures = 0;
        WalkTests(); InputTests(); LightTests(); DisplayTests(); GameTests(); CrewTests(); SceneTests();
        std::printf("\nSonuç: %s (%d hata)\n", failures == 0 ? "TAMAM" : "BAŞARISIZ", failures);
        return failures == 0 ? 0 : 1;
    }
}

NEBULA_TEST(cabin, "Gezilebilir kabin: yürüme, komut kanalı, RGB ışık, canlı ekran, cam malzemesi, sahne yerleşimi", Run, false)

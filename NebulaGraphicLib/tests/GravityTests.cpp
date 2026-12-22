// Kaynak: NebulaTests (gravity). N-cisim: CPU ve GPU (fp64) yolları aynı sonucu verir
#include "TestRegistry.h"
// Aşama 3 kabul testi: N-cisim ivmesi ve toplu rota yayılımı, CPU ve GPU (D3D11 + OpenGL, fp64) yolları.
#include "Engine/Physics/NBodyGravity.h"
#include "Engine/Physics/PhysicsWorld.h"
#include "Engine/Simulation/GpuGravity.h"
#include "Engine/Graphics/Renderer/Renderer.h"
#include "Engine/Graphics/Backends/DirectX11/DirectX11Backend.h"
#include "Engine/Graphics/Backends/OpenGL/OpenGLBackend.h"
#include "Engine/Scene/SceneSerializer.h"
#include <windows.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <vector>

namespace
{

using namespace Nebula;
static int g_fail = 0;
static void Check(bool ok, const char* what, double got = 0, double lim = 0)
{
    std::printf("  %s: %s  (%.3g, sınır %.3g)\n", ok ? "tamam" : "HATA", what, got, lim);
    if (!ok) ++g_fail;
}
static double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

static HWND HiddenWindow()
{
    WNDCLASSW wc{}; wc.lpfnWndProc = DefWindowProcW; wc.hInstance = GetModuleHandleW(nullptr); wc.lpszClassName = L"GravTestHidden";
    RegisterClassW(&wc);
    return CreateWindowExW(0, wc.lpszClassName, L"gizli", WS_OVERLAPPEDWINDOW, 0, 0, 64, 64, nullptr, nullptr, wc.hInstance, nullptr); // gösterilmez
}

// Dünya–Ay–Güneş + Ay yörüngesindeki araç (100 km, dairesel). Güneş merkezli eylemsiz çerçeve.
static bool g_moonFrame = true;
struct System { std::vector<PointMass> m; std::vector<double> v; };
static System EarthMoonCraft(bool withCraft)
{
    const double GMs = 1.32712440018e20, GMe = 3.986004418e14, GMm = 4.9048695e12;
    const double AU = 1.495978707e11, rEM = 3.844e8, rC = 1737.4e3 + 100e3;
    System s;
    const double vE = std::sqrt(GMs / AU), vM = std::sqrt((GMe + GMm) / rEM), vC = std::sqrt(GMm / rC);
    s.m.push_back({ { 0, 0, 0 }, GMs });                 s.v.insert(s.v.end(), { 0, 0, 0 });
    s.m.push_back({ { AU, 0, 0 }, GMe });                s.v.insert(s.v.end(), { 0, vE, 0 });
    s.m.push_back({ { AU + rEM, 0, 0 }, GMm });          s.v.insert(s.v.end(), { 0, vE + vM, 0 });
    if (withCraft) { s.m.push_back({ { AU + rEM + rC, 0, 0 }, 0.0 }); s.v.insert(s.v.end(), { 0, vE + vM, vC }); }
    // Galilei dönüşümü: orijin ve hız Ay'ın başlangıç durumuna taşınır (çerçeve eylemsiz kalır). Güneş merkezli
    // koordinatta 1 AU'daki ulp ~3e-5 m, Ay yörüngesinde her adımda ~1e-11 göreli yuvarlama demektir.
    if (g_moonFrame)
    {
        const double x0[3] = { s.m[2].x[0], s.m[2].x[1], s.m[2].x[2] }, v0[3] = { s.v[6], s.v[7], s.v[8] };
        for (size_t i = 0; i < s.m.size(); ++i) for (int k = 0; k < 3; ++k) { s.m[i].x[k] -= x0[k]; s.v[3 * i + k] -= v0[k]; }
    }
    return s;
}

static void RunBackend(const char* name, std::unique_ptr<IRenderBackend> backend, HWND hwnd)
{
    std::printf("\n=== %s ===\n", name);
    Renderer renderer(std::move(backend));
    BackendInitInfo init{}; init.nativeWindow = hwnd; init.width = 64; init.height = 64; init.vsyncEnabled = false;
    renderer.Initialize(init);
    std::printf("  cihaz: %s\n", renderer.GetDeviceDescription().c_str());
    if (!GpuGravity::IsSupported(renderer)) { std::printf("  fp64 compute yok: GPU yolu atlandı (seçenek kapalı kalır)\n"); renderer.Shutdown(); return; }
    {
        GpuGravity gpu(renderer);
        CpuGravity cpu;

        std::printf("[1] Tek ivme hesabı: rastgele 300 cisim (r 1e3..1e12 m) ve Dünya–Ay–Güneş–araç\n");
        {
            std::mt19937_64 rng(12345);
            std::uniform_real_distribution<double> u(-1.0, 1.0), lg(3.0, 12.0), lm(5.0, 20.0);
            std::vector<PointMass> b(300);
            for (auto& p : b) { const double s = std::pow(10.0, lg(rng)); for (double& c : p.x) c = u(rng) * s; p.gm = std::pow(10.0, lm(rng)); }
            b[7].gm = 0.0; // kütlesiz deneme parçacığı
            std::vector<double> ac(900), ag(900);
            cpu.Accelerations(b.data(), b.size(), ac.data());
            gpu.Accelerations(b.data(), b.size(), ag.data());
            double worst = 0;
            for (size_t i = 0; i < b.size(); ++i)
            {
                const double n = std::sqrt(ac[3*i]*ac[3*i] + ac[3*i+1]*ac[3*i+1] + ac[3*i+2]*ac[3*i+2]);
                const double d = std::sqrt(std::pow(ac[3*i]-ag[3*i],2) + std::pow(ac[3*i+1]-ag[3*i+1],2) + std::pow(ac[3*i+2]-ag[3*i+2],2));
                if (n > 0) worst = std::max(worst, d / n);
            }
            Check(worst < 1e-13, "CPU/GPU ivme göreli farkı (çok ölçekli rastgele küme)", worst, 1e-13);
            std::vector<double> ag2(900);
            gpu.Accelerations(b.data(), b.size(), ag2.data());
            Check(std::memcmp(ag.data(), ag2.data(), ag.size() * 8) == 0, "GPU iki çalıştırma bit bit aynı");
        }

        for (int frame = 0; frame < 2; ++frame)
        {
        g_moonFrame = frame == 0;
        std::printf("[2] 1 gün Dünya–Ay–Güneş–araç (100 km Ay yörüngesi), hız-Verlet h = 10 s, 8640 adım, %s\n",
            g_moonFrame ? "Ay'ın başlangıç dinlenme çerçevesi" : "Güneş merkezli çerçeve (bilgi: yuvarlama sınırı)");
        {
            const double h = 10.0; const uint32_t steps = 8640;
            System a = EarthMoonCraft(true), b = EarthMoonCraft(true), c = EarthMoonCraft(true);
            std::vector<PointMass> ta, tb, tc;
            double t0 = Now(); BuildMassiveTable(a.m.data(), a.v.data(), a.m.size(), h, steps, cpu, ta); const double tCpu = Now() - t0;
            t0 = Now(); BuildMassiveTable(b.m.data(), b.v.data(), b.m.size(), h, steps, gpu, tb); const double tGpu = Now() - t0;
            BuildMassiveTable(c.m.data(), c.v.data(), c.m.size(), h, steps, gpu, tc);
            const PointMass* ea = &ta[steps * 4]; const PointMass* eb = &tb[steps * 4];
            auto rel = [&](int body, int center) {
                double d = 0, r = 0;
                for (int k = 0; k < 3; ++k) { d += std::pow(ea[body].x[k] - eb[body].x[k], 2); r += std::pow(ea[body].x[k] - ea[center].x[k], 2); }
                return std::sqrt(d) / std::sqrt(r);
            };
            const double rc = rel(3, 2), rm = rel(2, 1), re = rel(1, 0);
            std::printf("    süre: CPU %.3f s, GPU %.3f s (adım başına eşzamanlı gönderme/okuma)\n", tCpu, tGpu);
            if (g_moonFrame) Check(rc <= 1e-9, "araç: Ay'a göre konum, CPU/GPU göreli fark", rc, 1e-9);
            else std::printf("    bilgi: araç CPU/GPU göreli fark %.3g\n", rc);
            Check(rm <= 1e-9, "Ay: Dünya'ya göre konum, CPU/GPU göreli fark", rm, 1e-9);
            Check(re <= 1e-9, "Dünya: Güneş'e göre konum, CPU/GPU göreli fark", re, 1e-9);
            Check(std::memcmp(tb.data(), tc.data(), tb.size() * sizeof(PointMass)) == 0, "GPU iki çalıştırma bit bit aynı");
            // Fiziksel akıl sağlığı: araç Ay'dan 100 km irtifada kalır (dairesel yörünge; Dünya/Güneş gelgiti küçük).
            double r = 0; for (int k = 0; k < 3; ++k) r += std::pow(ea[3].x[k] - ea[2].x[k], 2);
            const double alt = std::sqrt(r) - 1737.4e3;
            Check(std::fabs(alt - 100e3) < 5e3, "araç 1 gün sonra ~100 km irtifada (yörünge kararlı)", alt, 100e3);
            if (!g_moonFrame)
            {
                // Yuvarlama duyarlılığı: CPU'da aracın başlangıç konumu 1 ulp oynatılınca 1 günde oluşan fark.
                System p = EarthMoonCraft(true);
                p.m[3].x[0] = std::nextafter(p.m[3].x[0], 1e300);
                std::vector<PointMass> tp; BuildMassiveTable(p.m.data(), p.v.data(), p.m.size(), h, steps, cpu, tp);
                double d = 0, rr = 0;
                for (int k = 0; k < 3; ++k) { d += std::pow(tp[steps*4+3].x[k] - ea[3].x[k], 2); rr += std::pow(ea[3].x[k] - ea[2].x[k], 2); }
                std::printf("    bilgi: yalnız CPU, araç başlangıcı 1 ulp oynatılınca göreli fark %.3g (çerçevenin yuvarlama sınırı)\n", std::sqrt(d / rr));
            }
        }
        }
        g_moonFrame = true;

        std::printf("[3] Toplu rota yayılımı: 512 araç, 1 gün, h = 10 s, her 60 adımda örnek\n");
        {
            const double h = 10.0; const uint32_t steps = 8640, every = 60;
            System s = EarthMoonCraft(false);
            std::vector<PointMass> table;
            BuildMassiveTable(s.m.data(), s.v.data(), s.m.size(), h, steps, cpu, table);
            System s0 = EarthMoonCraft(true);
            const size_t M = 512;
            std::vector<double> probes(6 * M);
            std::mt19937_64 rng(7);
            std::normal_distribution<double> dv(0.0, 5.0);
            for (size_t i = 0; i < M; ++i)
            {
                for (int k = 0; k < 3; ++k) { probes[6*i+k] = s0.m[3].x[k]; probes[6*i+3+k] = s0.v[9+k] + dv(rng); }
            }
            std::vector<double> pc = probes, pg = probes, pg2 = probes;
            const uint32_t S = steps / every;
            std::vector<double> sc(M * S * 3), sg(M * S * 3), sg2(M * S * 3);
            BatchPropagation req; req.step = h; req.steps = steps; req.sampleEvery = every; req.massiveCount = 3; req.massiveTable = table.data();
            CpuBatchPropagator cp; GpuBatchPropagator gp(renderer);
            double t0 = Now(); cp.Propagate(req, pc.data(), M, sc.data()); const double tCpu = Now() - t0;
            t0 = Now(); gp.Propagate(req, pg.data(), M, sg.data()); const double tGpu = Now() - t0;
            gp.Propagate(req, pg2.data(), M, sg2.data());
            const PointMass& moon = table[steps * 3 + 2];
            double worst = 0, worstS = 0;
            for (size_t i = 0; i < M; ++i)
            {
                double d = 0, r = 0;
                for (int k = 0; k < 3; ++k) { d += std::pow(pc[6*i+k] - pg[6*i+k], 2); r += std::pow(pc[6*i+k] - moon.x[k], 2); }
                worst = std::max(worst, std::sqrt(d / r));
                for (uint32_t q = 0; q < S; ++q)
                {
                    const PointMass& mq = table[(size_t)(q + 1) * every * 3 + 2];
                    double ds = 0, rs = 0;
                    for (int k = 0; k < 3; ++k) { ds += std::pow(sc[(i*S+q)*3+k] - sg[(i*S+q)*3+k], 2); rs += std::pow(sc[(i*S+q)*3+k] - mq.x[k], 2); }
                    worstS = std::max(worstS, std::sqrt(ds / rs));
                }
            }
            std::printf("    süre: CPU %.3f s, GPU %.3f s\n", tCpu, tGpu);
            Check(worst <= 1e-9, "son konumlar (Ay'a göre) CPU/GPU göreli fark", worst, 1e-9);
            Check(worstS <= 1e-9, "144 örnek noktası CPU/GPU göreli fark", worstS, 1e-9);
            Check(std::memcmp(pg.data(), pg2.data(), pg.size() * 8) == 0 && std::memcmp(sg.data(), sg2.data(), sg.size() * 8) == 0, "GPU iki çalıştırma bit bit aynı");
            // Bağımsız denetim: araç 0'ı (CPU) aynı adımla elle yay: toplu yol tekil yolla aynı.
            std::vector<double> one(probes.begin(), probes.begin() + 6), oneS(S * 3);
            cp.Propagate(req, one.data(), 1, oneS.data());
            Check(std::memcmp(one.data(), pc.data(), 48) == 0, "toplu CPU yayılımı tek araçlık çağrıyla bit bit aynı");
        }

        std::printf("[4] PhysicsWorld: Ay iniş sahnesi, sahne ayarı gravityBackend = cpu / gpu, 2 s (480 adım)\n");
        {
            Scene sc, sg;
            if (!SceneSerializer::Load(sc, "Scenes/Test/OrionBulusma.nscene", nullptr)) { Check(false, "sahne okunur: Scenes/Test/OrionBulusma.nscene"); return; }
            if (!SceneSerializer::Load(sg, "Scenes/Test/OrionBulusma.nscene", nullptr)) { Check(false, "sahne okunur: Scenes/Test/OrionBulusma.nscene"); return; }
            sg.environment.gravityBackend = ComputeBackend::Gpu;
            PhysicsWorld wc, wg; wg.SetGpuGravity(&gpu);
            for (int i = 0; i < 480; ++i) { wc.Step(sc); wg.Step(sg); }
            Check(wg.GetDiagnostics().gravityBackend == ComputeBackend::Gpu, "GPU yolu kullanıldı");
            double worst = 0; int n = 0;
            for (const Entity& e : sc.Entities())
            {
                if (!e.rigidBody || e.rigidBody->kinematic) continue;
                const Entity* g = nullptr; for (const Entity& x : sg.Entities()) if (x.id == e.id) g = &x;
                const double d = std::sqrt(std::pow(e.transform.position.x - g->transform.position.x, 2) + std::pow(e.transform.position.y - g->transform.position.y, 2) + std::pow(e.transform.position.z - g->transform.position.z, 2));
                worst = std::max(worst, d); ++n;
            }
            Check(n > 0 && worst < 1e-6, "dinamik cisimlerin konum farkı (m)", worst, 1e-6);
            wg.SetGpuGravity(nullptr);
        }
    }
    renderer.Shutdown();
}

int Run(int, char**)
{
    setvbuf(stdout, nullptr, _IONBF, 0);
    SetConsoleOutputCP(CP_UTF8);
    HWND hwnd = HiddenWindow();
    RunBackend("Direct3D 11", std::make_unique<DirectX11Backend>(), hwnd);
    HWND hwnd2 = HiddenWindow();
    RunBackend("OpenGL", std::make_unique<OpenGLBackend>(), hwnd2);
    std::printf("\nSonuç: %s (%d hata)\n", g_fail == 0 ? "TAMAM" : "BAŞARISIZ", g_fail);
    return g_fail == 0 ? 0 : 1;
}
}

NEBULA_TEST(gravity, "N-cisim: CPU ve GPU (fp64) yolları aynı sonucu verir", Run, true)

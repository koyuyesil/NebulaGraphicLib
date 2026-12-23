// NebulaTests (mission): tarihî görev bölümlerinin ortak parçaları.
//   - NBodyPropagator: bozucusuz yayılım iki cisim (Kepler) çözümüyle aynı; ileri + geri yayılım başa döner.
//   - MissionPackage: Missions/ArtemisII/mission.json okunur; ISO UTC → JD (Meeus örnek 7.a: 1957-10-04.81 = 2436116,31).
//   - Serbest dönüş hedeflemesi (Artemis II): TLI 2026-04-02 23:49 UTC (+ yanmanın yarısı), yerberi 185 km; Ay'a en
//     yakın 2026-04-06 23:01 UTC, yüzeyden 6 544 km (NASA, görev paketi). Çözüm: hedefe uyar, dönüşte Dünya'ya iner.
#include "TestRegistry.h"
#define NOMINMAX
#include <windows.h>
#include "Engine/Orbital/FlybyTargeter.h"
#include "Engine/Orbital/Kepler.h"
#include "Runtime/Project/MissionPackage.h"
#include "../../example/AyGorevi/Tools/SceneBuilder/MissionScenes.h"
#include "Engine/Scene/SceneSerializer.h"
#include <filesystem>
#include <cmath>
#include <cstdio>
#include <string>

namespace
{
    using namespace Nebula;
    int fails = 0;
    void Check(bool ok, const char* what, double m, double e)
    {
        std::printf("  %s: %s  (ölçülen %.6g, sınır %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
        if (!ok) ++fails;
    }
    double Norm(const double a[3]) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

    int Run([[maybe_unused]] int argc, [[maybe_unused]] char** argv)
    {
        setvbuf(stdout, nullptr, _IONBF, 0);
        fails = 0;
        SetCurrentDirectoryA(argv[1]);
        using Body = Ephemeris::Body;
        const double muE = Ephemeris::Info(Body::Earth).gm;
        if (argc >= 3 && std::string(argv[2]) == "--generate")
        {
            // Geliştirici aracı. Sahnenin aslı dosyadır (düzenleyicide değiştirilir): var olanın üzerine yalnız --force ile yazılır.
            // "--generate --force <dosya>": yalnız o sahne yeniden yazılır.
            const bool force = argc >= 4 && std::string(argv[3]) == "--force";
            const std::string only = argc >= 5 ? argv[4] : "";
            const auto wanted = [&](const char* file) {
                if (!only.empty() && only != file) return false;
                if (force || !std::filesystem::exists(file)) return true;
                std::printf("%s var, atlandı (üzerine yazmak için: --generate --force)\n", file);
                return false;
            };
            const auto put = [&](const Scene& scene, const char* file) {
                std::string e;
                std::filesystem::create_directories(std::filesystem::path(file).parent_path());
                const bool ok = !scene.Entities().empty() && SceneSerializer::Save(scene, file, &e);
                std::printf(ok ? "%s yazıldı\n" : "sahne: %s %s\n", file, e.c_str());
                return ok;
            };
            using Section = NebulaApp::ArtemisSection;
            struct Item { Section section; const char* file; const char* name; };
            for (const Item& it : { Item{ Section::Launch, "Scenes/ArtemisII/Kalkis.nscene", "Artemis II · Kalkış ve kademe ayrılmaları" },
                     Item{ Section::Orbit, "Scenes/ArtemisII/Yorunge.nscene", "Artemis II · Yörünge ve sistem kontrolleri" },
                     Item{ Section::Return, "Scenes/ArtemisII/Donus.nscene", "Artemis II · Dönüş ve servis modülü ayrılması" },
                     Item{ Section::Tli, "Scenes/ArtemisII/AyaGecis.nscene", "Artemis II · Ay'a geçiş (TLI)" },
                     Item{ Section::Flyby, "Scenes/ArtemisII/AyYakinGecisi.nscene", "Artemis II · Ay yakın geçişi" } })
            {
                if (!wanted(it.file)) continue;
                Scene scene;
                Ephemeris::Use("");
                scene.name = it.name;
                NebulaApp::BuildArtemisScene(scene, it.section);
                if (!put(scene, it.file)) return 1;
            }
            if (wanted("Scenes/GunesSistemi.nscene"))
            {
                Scene scene;
                Ephemeris::Use("");
                NebulaApp::BuildSolarSystemScene(scene);
                scene.name = "Güneş sistemi";
                if (!put(scene, "Scenes/GunesSistemi.nscene")) return 1;
            }
            Ephemeris::Use("");
            // ISS savunması (kurgu oyun bölümü) ve ondan türetilen görsel test sahnesi
            if (wanted("Scenes/IssSavunma/IssSavunma.nscene"))
            {
                std::filesystem::create_directories("Scenes/IssSavunma");
                Scene scene;
                NebulaApp::BuildIssDefenseScene(scene);
                std::string e;
                if (!SceneSerializer::Save(scene, "Scenes/IssSavunma/IssSavunma.nscene", &e)) { std::printf("sahne: %s\n", e.c_str()); return 1; }
                std::printf("Scenes/IssSavunma/IssSavunma.nscene yazıldı\n");
                if (!wanted("Scenes/Test/SavasModelleri.nscene")) return 0;
                // Görsel test (Tests/scenarios/savas_modelleri.json): şablonlar etkin, oyuncunun önünde dizili.
                std::filesystem::create_directories("Scenes/Test");
                const Entity* player = nullptr;
                for (const Entity& x : scene.Entities()) if (x.name == "Muhafız") player = &x;
                const Geometry::DVec3 at = player ? player->transform.position : Geometry::DVec3{};
                const Geometry::Vec3 rot = player ? player->transform.rotationDeg : Geometry::Vec3{};
                double R[9];
                if (player) RotationMatrix(player->transform, R);
                int k = 0;
                for (Entity& x : scene.Entities())
                    if (x.combat && (x.name == "Şablon Avcı" || x.name == "Şablon Dron"))
                    {
                        x.active = true;
                        // Avcı oyuncuya ateş eder (izli mermi ve çarpma parlaması görsel denetimi); dron otonomisiz durur.
                        if (k == 0) { x.combat->autonomyTarget = "Muhafız"; x.combat->standoff = 60.0; }
                        else x.combat->autonomy = CombatAutonomy::None;
                        x.name = k == 0 ? "Avcı" : "Dron";
                        const double off = 25.0 + 12.0 * k, side = k == 0 ? -6.0 : 6.0;
                        x.transform.position = { at.x + R[1] * off + R[0] * side, at.y + R[4] * off + R[3] * side, at.z + R[7] * off + R[6] * side };
                        x.transform.rotationDeg = rot;
                        if (x.rigidBody && player) for (int i = 0; i < 3; ++i) x.rigidBody->velocity[i] = player->rigidBody->velocity[i];
                        ++k;
                    }
                scene.environment.encounter.clear();
                if (!SceneSerializer::Save(scene, "Scenes/Test/SavasModelleri.nscene", &e)) { std::printf("sahne: %s\n", e.c_str()); return 1; }
                std::printf("Scenes/Test/SavasModelleri.nscene yazıldı\n");
            }
            for (const auto& [section, file] : { std::pair{ NebulaApp::DefenseSection::Patrol, "Scenes/IssSavunma/Devriye.nscene" },
                     std::pair{ NebulaApp::DefenseSection::Endless, "Scenes/IssSavunma/SonsuzNobet.nscene" } })
            {
                if (!wanted(file)) continue;
                Scene scene;
                Ephemeris::Use("");
                NebulaApp::BuildIssDefenseScene(scene, section);
                if (!put(scene, file)) return 1;
            }
            // Görsel test sahnesi: gökyüzü doğrulama (Tests/scenarios/gokyuzu_dogrulama.json).
            if (wanted("Scenes/Test/GokyuzuDogrulama.nscene"))
            {
                std::filesystem::create_directories("Scenes/Test");
                Scene scene;
                NebulaApp::BuildSkyValidationScene(scene);
                std::string e;
                if (!SceneSerializer::Save(scene, "Scenes/Test/GokyuzuDogrulama.nscene", &e)) { std::printf("sahne: %s\n", e.c_str()); return 1; }
                std::printf("Scenes/Test/GokyuzuDogrulama.nscene yazıldı\n");
            }
            return 0;
        }

        // Yayıcı: bozucusuz → Kepler
        {
            Orbital::NBodyPropagator p(Body::Earth, {});
            Kepler::Elements el;
            el.a = 2.4e7; el.e = 0.7; el.inclinationDeg = 28.5; el.raanDeg = 40.0; el.argPeriapsisDeg = 70.0; el.meanAnomalyDeg = 10.0;
            const Kepler::State k0 = Kepler::FromElements(muE, el);
            Kepler::State k1;
            Kepler::Propagate(muE, k0, 86400.0, k1);
            Orbital::CartesianState s;
            for (int i = 0; i < 3; ++i) { s.r[i] = k0.r[i]; s.v[i] = k0.v[i]; }
            p.Propagate(2461000.0, s, 2461001.0);
            const double d[3] = { s.r[0] - k1.r[0], s.r[1] - k1.r[1], s.r[2] - k1.r[2] };
            Check(Norm(d) < 1.0, "bozucusuz yayılım = Kepler (1 gün, e = 0,7; konum farkı m)", Norm(d), 1.0);
            p.Propagate(2461001.0, s, 2461000.0);
            const double b[3] = { s.r[0] - k0.r[0], s.r[1] - k0.r[1], s.r[2] - k0.r[2] };
            Check(Norm(b) < 5.0, "ileri + geri yayılım başa döner (m)", Norm(b), 5.0);
        }

        // Görev paketi
        NebulaApp::MissionPackage artemis;
        std::string err;
        {
            const double jd = NebulaApp::JulianDateFromIso("1957-10-04T19:26:24Z");
            Check(std::fabs(jd - 2436116.31) < 1e-6, "ISO → JD (Meeus örnek 7.a)", jd, 2436116.31);
            const bool ok = artemis.Load("Missions/ArtemisII/mission.json", &err);
            Check(ok && artemis.chapters.size() == 6, "Artemis II paketi okunur (6 bölüm)", double(artemis.chapters.size()), 6);
            if (!ok) { std::printf("  %s\n", err.c_str()); return 1; }
        }
        const NebulaApp::MissionEvent* tli = artemis.FindEvent("TLI yanması");
        const NebulaApp::MissionEvent* peri = artemis.FindEvent("Pericynthion");
        Check(tli && peri, "TLI ve pericynthion olayları pakette", (tli && peri) ? 1 : 0, 1);
        if (!tli || !peri) return 1;

        // Serbest dönüş hedeflemesi
        {
            Orbital::NBodyPropagator p(Body::Earth, { Body::Moon, Body::Sun });
            Orbital::FreeReturnTarget t;
            t.jdPerigee = tli->jd + 175.0 / 86400.0;   // 5 dk 49 s yanmanın ortası
            t.perigeeRadius = 6378137.0 + 185e3;
            t.jdClosest = peri->jd;
            t.closestRadius = Ephemeris::Info(Body::Moon).radius + 6544e3;
            const Orbital::FreeReturnSolution s = Orbital::SolveFreeReturn(p, t);
            const double rp = t.perigeeRadius, ra = 6378137.0 + 70000e3;
            const double vHeo = std::sqrt(muE * (2.0 / rp - 2.0 / (rp + ra)));
            std::printf("  çözüm: işaret %+d, α %.3f°, v %.2f m/s (YYY yerberi hızı %.2f, Δv %.1f m/s), %d yineleme\n", s.sign, s.alphaDeg,
                s.speed, vHeo, s.speed - vHeo, s.iterations);
            std::printf("  Ay'a en yakın: %.1f km yüzeyden, zaman farkı %.2f s; dönüşte yerberi %.1f km (JD %.4f)\n",
                (s.approach.distance - Ephemeris::Info(Body::Moon).radius) / 1e3, s.timeError, (s.returnPerigeeRadius - 6378137.0) / 1e3,
                s.returnPerigeeJd);
            Check(s.ok, "serbest dönüş çözüldü", s.ok, 1);
            Check(std::fabs(s.timeError) < 1.0, "en yakın an hedefte (s)", std::fabs(s.timeError), 1.0);
            Check(std::fabs(s.distanceError) < 100.0, "en yakın uzaklık hedefte (m)", std::fabs(s.distanceError), 100.0);
            Check(s.returnPerigeeRadius < 6378137.0 + 200e3, "itkisiz dönüşte Dünya'ya iner (yerberi < 200 km)", (s.returnPerigeeRadius - 6378137.0) / 1e3, 200);
            Check(s.speed - vHeo > 300.0 && s.speed - vHeo < 450.0, "TLI Δv (itkili) NASA 388 m/s mertebesinde", s.speed - vHeo, 388);
            std::printf("  adım sayısı: %d\n", p.Steps());
        }

        // Ay geçişi bölümünün başlangıcı: TLI eksik yanmış yörüngenin öngörülen yakın geçişi düzeltme gerektirir ama
        // ulaşılabilir (birkaç m/s).
        {
            const NebulaApp::ArtemisTrajectory traj = NebulaApp::SolveArtemisTrajectory();
            const Orbital::NBodyPropagator p = NebulaApp::ArtemisPropagator();
            Orbital::CartesianState s = traj.solution.postBurn;
            const double v = Norm(s.v);
            for (int k = 0; k < 3; ++k) s.v[k] -= s.v[k] / v * NebulaApp::ArtemisFlybyDispersion;
            const Orbital::Approach a = p.ClosestApproach(traj.target.jdPerigee, s, traj.target.jdClosest + 2.0, Body::Moon);
            const double alt = (a.distance - Ephemeris::Info(Body::Moon).radius) / 1e3;
            std::printf("  sapmalı yörünge (TLI %.1f m/s eksik): yakın geçiş %.0f km, %.2f saat geç\n", NebulaApp::ArtemisFlybyDispersion, alt,
                (a.jd - traj.target.jdClosest) * 24.0);
            Check(a.found && (alt < 6000.0 || alt > 7100.0), "sapmalı yörünge hedef bandın dışında (km)", alt, 6544);
            Check(a.found && alt > 0.0 && alt < 30000.0, "sapma düzeltilebilir büyüklükte (km)", alt, 30000);
        }

        std::printf("\nSonuç: %s (%d hata)\n", fails == 0 ? "TAMAM" : "BAŞARISIZ", fails);
        return fails == 0 ? 0 : 1;
    }
}

NEBULA_TEST(mission, "Tarihî görevler: N-cisim yayıcı, görev paketi, serbest dönüş hedeflemesi (Artemis II)", Run, false)

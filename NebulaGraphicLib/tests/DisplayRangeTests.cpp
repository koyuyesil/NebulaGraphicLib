// Kaynak: NebulaTests (displayrange). Gösterim uzaklığı (Orbital/OrbitSelection): basamaklar, otomatik seçim, yüzeye uzaklık,
// Tab adaylarının süzülmesi (PilotAssist::CycleTarget) ve ayar adlarının gidiş-dönüşü.
#include "TestRegistry.h"
#include "Engine/Orbital/OrbitSelection.h"
#include "Engine/Vehicle/PilotAssist.h"
#include <cmath>
#include <cstdio>

namespace
{
using namespace Nebula;
static int fails = 0;
static void Check(bool ok, const char* what, double m, double e)
{
    std::printf("  %s: %s  (ölçülen %.6g, sınır/beklenen %.6g)\n", ok ? "tamam" : "HATA", what, m, e);
    if (!ok) ++fails;
}

static EntityId Add(Scene& s, const char* name, double x, double bodyRadius)
{
    Entity& e = s.CreateEntity(name);
    e.transform.position = { x, 0.0, 0.0 };
    e.marker = MarkerComponent{};
    e.marker->bodyRadius = bodyRadius;
    return e.id;
}

int Run(int, char**)
{
    namespace OS = OrbitSelection;
    std::printf("[1] Basamaklar ve otomatik seçim\n");
    Check(OS::AutoRange(15.0) == 1.0e6, "yakın kamerada 1000 km", OS::AutoRange(15.0), 1.0e6);
    Check(OS::AutoRange(4.0e7) == 1.0e9, "haritada (40 000 km) 1 000 000 km", OS::AutoRange(4.0e7), 1.0e9);
    Check(OS::AutoRange(1.0e13) == 0.0, "çok uzakta sınırsız", OS::AutoRange(1.0e13), 0.0);
    bool roundTrip = true;
    for (int i = -1; i <= OS::RangeStepCount; ++i) roundTrip = roundTrip && OS::ParseRangeSetting(OS::RangeSettingName(i)) == i;
    Check(roundTrip, "ayar adı gidiş-dönüş", roundTrip, 1);
    std::printf("    etiketler: %s, %s, %s, %s\n", OS::RangeLabel(1.0e5).c_str(), OS::RangeLabel(1.0e7).c_str(),
        OS::RangeLabel(OS::AstronomicalUnit).c_str(), OS::RangeLabel(0.0).c_str());

    std::printf("[2] Yüzeye uzaklık ve Tab süzgeci\n");
    Scene s;
    const EntityId self = Add(s, "araç", 0.0, 0.0);
    s.Find(self)->marker.reset();
    const EntityId nearSat = Add(s, "yakın uydu", 5.0e4, 0.0);          // 50 km
    const EntityId farSat = Add(s, "uzak uydu", 3.0e6, 0.0);            // 3000 km
    const EntityId planet = Add(s, "gezegen", 6.8e6, 6.4e6);            // yüzeyi 400 km
    const double ds = OS::SurfaceDistance(*s.Find(planet), Math::DVec3{ 0, 0, 0 });
    Check(std::fabs(ds - 4.0e5) < 1e-6, "gezegene uzaklık yüzeye ölçülür", ds, 4.0e5);

    PilotAssist pilot;
    pilot.vehicle = self;
    pilot.selectionRange = 5.0e5;   // 500 km
    int seenNear = 0, seenFar = 0, seenPlanet = 0;
    for (int i = 0; i < 8; ++i)
    {
        pilot.CycleTarget(s, 1);
        seenNear += pilot.target == nearSat;
        seenFar += pilot.target == farSat;
        seenPlanet += pilot.target == planet;
    }
    Check(seenNear > 0 && seenPlanet > 0, "500 km içindekiler seçilir", seenNear + seenPlanet, 2);
    Check(seenFar == 0, "3000 km'deki uydu Tab'da atlanır", seenFar, 0);
    pilot.selectionRange = 0.0;
    seenFar = 0;
    for (int i = 0; i < 8; ++i) { pilot.CycleTarget(s, 1); seenFar += pilot.target == farSat; }
    Check(seenFar > 0, "sınırsızda hepsi seçilir", seenFar, 1);

    std::printf(fails ? "\nBAŞARISIZ: %d\n" : "\nTümü başarılı.\n", fails);
    return fails ? 1 : 0;
}
}

NEBULA_TEST(displayrange, "Gösterim uzaklığı: basamaklar, otomatik seçim, yüzeye uzaklık, Tab süzgeci", Run, false)

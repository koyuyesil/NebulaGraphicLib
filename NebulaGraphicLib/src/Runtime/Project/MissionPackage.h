#pragma once

// Görev paketi (Missions/<Görev>/mission.json, "NebulaMission 1"; şema Missions/mission.schema.json): tarihî görevin
// bölümleri (chapter'ın adımları), UTC olay zamanları, amaç ve görev listeleri, kaynaklar. Bölüm sahneleri tarihlerini
// buradan alır (ScenePresets görev sahneleri, testler); menü ve HUD amaç/görev metnini buradan gösterir.
// Uçuş efemerisi (trajectory.pathAsset) yalnız testte referanstır: oyundaki rota fizikle yürütülür.

#include <string>
#include <vector>

namespace NebulaApp
{
    struct MissionEvent
    {
        std::string label;
        std::string atUtc;
        double jd = 0.0;
        std::string sourceId;
    };

    struct MissionChapter
    {
        std::string id, title, objective;
        std::string startUtc, endUtc;
        double startJd = 0.0, endJd = 0.0;
        std::vector<std::string> tasks;
        std::vector<MissionEvent> events;
    };

    struct MissionSource { std::string id, title, url; };

    // Zaman çizelgesi aşaması ("timeline"): kalkıştan saniye (T+) ve fizik algılayıcısı (Gameplay/MissionTimeline.h).
    struct MissionTimelineItem
    {
        std::string label;
        double tPlus = 0.0;
        std::string detect, sourceId;
    };

    struct MissionPackage
    {
        std::string id, title;
        std::vector<MissionChapter> chapters;
        std::vector<MissionSource> sources;
        std::vector<MissionTimelineItem> timeline;
        double launchJd = 0.0;   // missionWindowUtc.start (kalkış)

        bool Load(const std::string& path, std::string* error = nullptr);
        const MissionChapter* Find(const std::string& chapterId) const;
        // Etiketi verilen metni içeren ilk olay (yoksa nullptr).
        const MissionEvent* FindEvent(const std::string& labelPart) const;
    };

    // ISO 8601 UTC ("2026-04-02T23:49:00Z", kesirli saniye olabilir) → Jülyen günü. Gregoryen takvim (Meeus,
    // "Astronomical Algorithms", böl. 7). Başarısızsa 0.
    double JulianDateFromIso(const std::string& utc);
}

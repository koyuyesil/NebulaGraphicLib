#include "MissionPackage.h"

#include "../Core/Json.h"
#include "../../Engine/Core/Utf8Path.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace NebulaApp
{
    double JulianDateFromIso(const std::string& utc)
    {
        int Y = 0, M = 0, D = 0, h = 0, m = 0;
        double s = 0.0;
        if (sscanf_s(utc.c_str(), "%d-%d-%dT%d:%d:%lf", &Y, &M, &D, &h, &m, &s) < 3) return 0.0;
        // Meeus Denk. 7.1: Ocak ve Şubat önceki yılın 13. ve 14. ayıdır.
        if (M <= 2) { Y -= 1; M += 12; }
        const int A = Y / 100;
        const int B = 2 - A + A / 4;
        const double day = D + (h + (m + s / 60.0) / 60.0) / 24.0;
        return std::floor(365.25 * (Y + 4716)) + std::floor(30.6001 * (M + 1)) + day + B - 1524.5;
    }

    bool MissionPackage::Load(const std::string& path, std::string* error)
    {
        std::ifstream in(Nebula::Core::Utf8Path(path), std::ios::binary);
        if (!in)
        {
            if (error) *error = "Görev paketi açılamadı: " + path;
            return false;
        }
        std::ostringstream text;
        text << in.rdbuf();
        Json j;
        if (!Json::Parse(text.str(), j, error)) return false;
        if (j["format"].AsString("") != "NebulaMission 1")
        {
            if (error) *error = "Görev paketi biçimi tanınmıyor: " + path;
            return false;
        }
        id = j["id"].AsString("");
        title = j["title"].AsString("");
        chapters.clear();
        for (const Json& c : j["chapters"].Items())
        {
            MissionChapter ch;
            ch.id = c["id"].AsString("");
            ch.title = c["title"].AsString("");
            ch.objective = c["objective"].AsString("");
            ch.startUtc = c["startUtc"].AsString("");
            ch.endUtc = c["endUtc"].AsString("");
            ch.startJd = JulianDateFromIso(ch.startUtc);
            ch.endJd = JulianDateFromIso(ch.endUtc);
            for (const Json& t : c["tasks"].Items()) ch.tasks.push_back(t.AsString(""));
            for (const Json& e : c["events"].Items())
            {
                MissionEvent ev;
                ev.label = e["label"].AsString("");
                ev.atUtc = e["atUtc"].AsString("");
                ev.jd = JulianDateFromIso(ev.atUtc);
                ev.sourceId = e["sourceId"].AsString("");
                ch.events.push_back(std::move(ev));
            }
            chapters.push_back(std::move(ch));
        }
        launchJd = JulianDateFromIso(j["missionWindowUtc"]["start"].AsString(""));
        timeline.clear();
        for (const Json& t : j["timeline"].Items())
            timeline.push_back({ t["label"].AsString(""), t["tPlus"].AsNumber(0.0), t["detect"].AsString(""), t["sourceId"].AsString("") });
        sources.clear();
        for (const Json& s : j["sources"].Items())
            sources.push_back({ s["id"].AsString(""), s["title"].AsString(""), s["url"].AsString("") });
        return true;
    }

    const MissionChapter* MissionPackage::Find(const std::string& chapterId) const
    {
        for (const MissionChapter& c : chapters) if (c.id == chapterId) return &c;
        return nullptr;
    }

    const MissionEvent* MissionPackage::FindEvent(const std::string& labelPart) const
    {
        for (const MissionChapter& c : chapters)
            for (const MissionEvent& e : c.events) if (e.label.find(labelPart) != std::string::npos) return &e;
        return nullptr;
    }
}

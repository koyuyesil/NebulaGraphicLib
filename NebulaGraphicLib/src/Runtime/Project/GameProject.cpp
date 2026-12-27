#include "GameProject.h"

#include "../../Engine/Orbital/OrbitSelection.h"
#include "NebulaVersion.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace NebulaApp
{
    namespace
    {
        std::string Str(const Json& j, const char* key, const std::string& fallback) { return j[key].AsString(fallback); }
        bool Bool(const Json& j, const char* key, bool fallback) { return j[key].AsBool(fallback); }
        float Num(const Json& j, const char* key, float fallback) { return static_cast<float>(j[key].AsNumber(fallback)); }
        uint32_t UInt(const Json& j, const char* key, uint32_t fallback, uint32_t minValue)
        {
            const double v = j[key].AsNumber(static_cast<double>(fallback));
            return static_cast<uint32_t>(std::max<double>(minValue, v));
        }
    }

    // ---------------- PlayerSettings ----------------

    Json PlayerSettings::ToJson() const
    {
        Json j = Json::MakeObject();
        j.Set("width", width);
        j.Set("height", height);
        j.Set("fullscreen", fullscreen);
        j.Set("backend", backend);
        j.Set("vsync", vsync);
        j.Set("antialiasing", antialiasing);
        j.Set("bloom", bloom);
        j.Set("exposure", exposure);
        j.Set("sensor", sensor);
        j.Set("clouds", clouds);
        j.Set("orbitDisplay", orbitDisplay);
        j.Set("displayRange", displayRange);
        j.Set("toneMapper", toneMapper);
        j.Set("glare", glare);
        j.Set("realScaleFov", realScaleFov);
        j.Set("eyeDistanceCm", eyeDistanceCm);
        j.Set("screenHeightCm", screenHeightCm);
        j.Set("masterVolume", masterVolume);
        j.Set("musicVolume", musicVolume);
        j.Set("effectsVolume", effectsVolume);
        j.Set("cameraShake", cameraShake);
        j.Set("screenFlash", screenFlash);
        j.Set("vibration", vibration);
        j.Set("cameraEffects", cameraEffects);
        j.Set("mouseSensitivity", mouseSensitivity);
        j.Set("invertPitch", invertPitch);
        j.Set("showFps", showFps);
        j.Set("developerMode", developerMode);
        return j;
    }

    void PlayerSettings::FromJson(const Json& j)
    {
        width = UInt(j, "width", width, 320);
        height = UInt(j, "height", height, 240);
        fullscreen = Bool(j, "fullscreen", fullscreen);
        backend = Str(j, "backend", backend);
        if (backend != "d3d11" && backend != "opengl") backend = "d3d11";
        vsync = Bool(j, "vsync", vsync);
        antialiasing = Bool(j, "antialiasing", antialiasing);
        bloom = Bool(j, "bloom", bloom);
        exposure = std::clamp(Num(j, "exposure", exposure), 0.1f, 8.0f);
        sensor = Str(j, "sensor", sensor);
        if (sensor != "camera" && sensor != "eye") sensor = "camera";
        toneMapper = Str(j, "toneMapper", toneMapper);
        clouds = Str(j, "clouds", clouds);
        if (clouds != "shell" && clouds != "layered" && clouds != "volumetric") clouds = "shell";
        orbitDisplay = Str(j, "orbitDisplay", orbitDisplay);
        if (orbitDisplay != "off" && orbitDisplay != "selected" && orbitDisplay != "all") orbitDisplay = "selected";
        displayRange = Nebula::OrbitSelection::RangeSettingName(Nebula::OrbitSelection::ParseRangeSetting(Str(j, "displayRange", displayRange)));
        if (toneMapper != "agx" && toneMapper != "pbrneutral" && toneMapper != "aces" && toneMapper != "reinhard") toneMapper = "agx";
        glare = Bool(j, "glare", glare);
        realScaleFov = Bool(j, "realScaleFov", realScaleFov);
        eyeDistanceCm = std::clamp(Num(j, "eyeDistanceCm", eyeDistanceCm), 10.0f, 1000.0f);
        screenHeightCm = std::clamp(Num(j, "screenHeightCm", screenHeightCm), 0.0f, 1000.0f);
        masterVolume = std::clamp(Num(j, "masterVolume", masterVolume), 0.0f, 1.0f);
        musicVolume = std::clamp(Num(j, "musicVolume", musicVolume), 0.0f, 1.0f);
        effectsVolume = std::clamp(Num(j, "effectsVolume", effectsVolume), 0.0f, 1.0f);
        cameraShake = std::clamp(Num(j, "cameraShake", cameraShake), 0.0f, 1.0f);
        screenFlash = std::clamp(Num(j, "screenFlash", screenFlash), 0.0f, 1.0f);
        vibration = std::clamp(Num(j, "vibration", vibration), 0.0f, 1.0f);
        cameraEffects = Bool(j, "cameraEffects", cameraEffects);
        mouseSensitivity = std::clamp(Num(j, "mouseSensitivity", mouseSensitivity), 0.1f, 5.0f);
        invertPitch = Bool(j, "invertPitch", invertPitch);
        showFps = Bool(j, "showFps", showFps);
        developerMode = Bool(j, "developerMode", developerMode);
    }

    // ---------------- GameProject ----------------

    bool GameProject::IsCompatible(const std::string& projectVersion, const std::string& engine)
    {
        if (projectVersion.empty()) return true;
        int project[2] = { -1, -1 }, sdk[2] = { -1, -1 };
        auto parse = [](const std::string& text, int out[2]) {
            const size_t dot = text.find('.');
            if (dot == std::string::npos) return false;
            try { out[0] = std::stoi(text.substr(0, dot)); out[1] = std::stoi(text.substr(dot + 1)); }
            catch (const std::exception&) { return false; }
            return out[0] >= 0 && out[1] >= 0;
        };
        if (!parse(projectVersion, project) || !parse(engine, sdk)) return false;
        if (project[0] != sdk[0]) return false;
        return project[0] == 0 ? project[1] == sdk[1] : project[1] <= sdk[1];
    }

    std::string GameProject::MakeId(const std::string& text)
    {
        std::string stem = std::filesystem::u8path(text).stem().u8string();
        std::string id;
        for (const char c : stem)
        {
            const unsigned char u = static_cast<unsigned char>(c);
            if (std::isalnum(u)) id += static_cast<char>(std::tolower(u));
            else if (u >= 0x80) id += c; // UTF-8 harfleri korunur
            else if (!id.empty() && id.back() != '_') id += '_';
        }
        while (!id.empty() && id.back() == '_') id.pop_back();
        return id.empty() ? std::string("level") : id;
    }

    std::string GameProject::LevelId(size_t index) const
    {
        if (index >= levels.size()) return {};
        const GameLevel& l = levels[index];
        return l.id.empty() ? MakeId(l.scene.empty() ? l.title : l.scene) : l.id;
    }

    Json GameProject::ToJson() const
    {
        Json j = Json::MakeObject();
        j.Set("format", "NebulaGame 1");
        j.Set("engineVersion", engineVersion.empty() ? std::string(NEBULA_ENGINE_VERSION) : engineVersion);
        j.Set("name", name);
        j.Set("version", version);
        j.Set("developer", developer);
        j.Set("about", about);
        j.Set("scriptsDir", scriptsDir);

        Json levelArray = Json::MakeArray();
        for (const GameLevel& l : levels)
        {
            Json lj = Json::MakeObject();
            lj.Set("id", l.id);
            lj.Set("title", l.title);
            lj.Set("description", l.description);
            lj.Set("scene", l.scene);
            lj.Set("lockedUntilPrevious", l.lockedUntilPrevious);
            if (!l.chapter.empty()) lj.Set("chapter", l.chapter);
            if (!l.mission.empty()) lj.Set("mission", l.mission);
            if (!l.missionChapter.empty()) lj.Set("missionChapter", l.missionChapter);
            levelArray.Push(std::move(lj));
        }
        j.Set("levels", std::move(levelArray));

        Json m = Json::MakeObject();
        m.Set("title", menu.title);
        m.Set("subtitle", menu.subtitle);
        m.Set("backgroundScene", menu.backgroundScene);
        m.Set("orbitSpeedDeg", menu.orbitSpeedDeg);
        m.Set("cameraDistance", menu.cameraDistance);
        m.Set("cameraPitchDeg", menu.cameraPitchDeg);
        m.Set("currentDate", menu.currentDate);
        m.Set("accent", ColorToJson(menu.accent));
        m.Set("panel", ColorToJson(menu.panel));
        m.Set("text", ColorToJson(menu.text));
        m.Set("muted", ColorToJson(menu.muted));
        m.Set("backdrop", ColorToJson(menu.backdrop));
        m.Set("layout", menu.layout == 1 ? "center" : "left");
        m.Set("showLevelSelect", menu.showLevelSelect);
        m.Set("showSettings", menu.showSettings);
        m.Set("showAbout", menu.showAbout);
        Json labels = Json::MakeObject();
        const MenuLabels& L = menu.labels;
        labels.Set("play", L.play);
        labels.Set("resume", L.resume);
        labels.Set("levels", L.levels);
        labels.Set("settings", L.settings);
        labels.Set("about", L.about);
        labels.Set("quit", L.quit);
        labels.Set("back", L.back);
        labels.Set("pauseTitle", L.pauseTitle);
        labels.Set("restart", L.restart);
        labels.Set("mainMenu", L.mainMenu);
        m.Set("labels", std::move(labels));
        j.Set("menu", std::move(m));

        j.Set("defaults", defaults.ToJson());
        return j;
    }

    void GameProject::FromJson(const Json& j)
    {
        *this = GameProject{};
        engineVersion = Str(j, "engineVersion", "");
        name = Str(j, "name", name);
        version = Str(j, "version", version);
        developer = Str(j, "developer", developer);
        about = Str(j, "about", about);
        scriptsDir = Str(j, "scriptsDir", scriptsDir);
        for (const Json& lj : j["levels"].Items())
        {
            GameLevel l;
            l.id = Str(lj, "id", "");
            l.title = Str(lj, "title", "");
            l.description = Str(lj, "description", "");
            l.scene = Str(lj, "scene", "");
            l.lockedUntilPrevious = Bool(lj, "lockedUntilPrevious", false);
            l.chapter = Str(lj, "chapter", "");
            l.mission = Str(lj, "mission", "");
            l.missionChapter = Str(lj, "missionChapter", "");
            if (l.title.empty()) l.title = std::filesystem::u8path(l.scene).stem().u8string();
            levels.push_back(std::move(l));
        }
        const Json& m = j["menu"];
        menu.title = Str(m, "title", menu.title);
        menu.subtitle = Str(m, "subtitle", menu.subtitle);
        menu.backgroundScene = Str(m, "backgroundScene", menu.backgroundScene);
        menu.orbitSpeedDeg = Num(m, "orbitSpeedDeg", menu.orbitSpeedDeg);
        menu.cameraDistance = m["cameraDistance"].AsNumber(menu.cameraDistance);
        menu.cameraPitchDeg = Num(m, "cameraPitchDeg", menu.cameraPitchDeg);
        menu.currentDate = Bool(m, "currentDate", menu.currentDate);
        ReadColor(m["accent"], menu.accent);
        ReadColor(m["panel"], menu.panel);
        ReadColor(m["text"], menu.text);
        ReadColor(m["muted"], menu.muted);
        ReadColor(m["backdrop"], menu.backdrop);
        menu.layout = Str(m, "layout", "left") == "center" ? 1 : 0;
        menu.showLevelSelect = Bool(m, "showLevelSelect", menu.showLevelSelect);
        menu.showSettings = Bool(m, "showSettings", menu.showSettings);
        menu.showAbout = Bool(m, "showAbout", menu.showAbout);
        const Json& labels = m["labels"];
        MenuLabels& L = menu.labels;
        L.play = Str(labels, "play", L.play);
        L.resume = Str(labels, "resume", L.resume);
        L.levels = Str(labels, "levels", L.levels);
        L.settings = Str(labels, "settings", L.settings);
        L.about = Str(labels, "about", L.about);
        L.quit = Str(labels, "quit", L.quit);
        L.back = Str(labels, "back", L.back);
        L.pauseTitle = Str(labels, "pauseTitle", L.pauseTitle);
        L.restart = Str(labels, "restart", L.restart);
        L.mainMenu = Str(labels, "mainMenu", L.mainMenu);
        defaults.FromJson(j["defaults"]);
        exportDir = Str(j["export"], "outputDir", "");
        exportZip = Bool(j["export"], "zip", false);
    }

    bool GameProject::Load(const std::string& path, std::string* error)
    {
        Json j;
        if (!Json::LoadFile(path, j, error)) return false;
        if (!j.IsObject()) { if (error) *error = path + ": kök bir JSON nesnesi olmalı"; return false; }
        const std::string writtenWith = j["engineVersion"].AsString("");
        if (!IsCompatible(writtenWith, NEBULA_ENGINE_VERSION))
        {
            if (error) *error = "Proje Nebula " + writtenWith + " ile yazılmış; bu motorun sürümü " NEBULA_ENGINE_VERSION ", uyumsuz.";
            return false;
        }
        FromJson(j);
        return true;
    }

    bool GameProject::Save(const std::string& path, std::string* error) const
    {
        return ToJson().SaveFile(path, error);
    }

    // ---------------- GameProgress ----------------

    LevelProgress* GameProgress::Find(const std::string& id)
    {
        for (auto& [k, v] : levels)
            if (k == id) return &v;
        return nullptr;
    }

    const LevelProgress* GameProgress::Find(const std::string& id) const
    {
        for (const auto& [k, v] : levels)
            if (k == id) return &v;
        return nullptr;
    }

    LevelProgress& GameProgress::Get(const std::string& id)
    {
        if (LevelProgress* p = Find(id)) return *p;
        levels.emplace_back(id, LevelProgress{});
        return levels.back().second;
    }

    bool GameProgress::IsUnlocked(const GameProject& project, size_t levelIndex) const
    {
        if (levelIndex >= project.levels.size() || !project.levels[levelIndex].Playable()) return false;
        if (levelIndex == 0 || !project.levels[levelIndex].lockedUntilPrevious) return true;
        // Önceki bölüm: aynı chapter'da, bu bölümden önceki oynanabilir bölüm.
        size_t prev = levelIndex;
        bool found = false;
        while (prev > 0 && !found)
        {
            --prev;
            found = project.levels[prev].chapter == project.levels[levelIndex].chapter && project.levels[prev].Playable();
        }
        if (!found) return true;
        const LevelProgress* previous = Find(project.LevelId(prev));
        return previous && previous->completed;
    }

    bool GameProgress::Load(const std::string& path)
    {
        Json j;
        if (!Json::LoadFile(path, j, nullptr)) return false;
        *this = GameProgress{};
        lastLevel = j["lastLevel"].AsString("");
        for (const auto& [id, lj] : j["levels"].Members())
        {
            LevelProgress p;
            p.completed = lj["completed"].AsBool(false);
            p.bestTime = lj["bestTime"].AsNumber(0.0);
            p.bestScore = static_cast<int>(lj["bestScore"].AsNumber(0.0));
            levels.emplace_back(id, p);
        }
        return true;
    }

    bool GameProgress::Save(const std::string& path) const
    {
        Json j = Json::MakeObject();
        j.Set("lastLevel", lastLevel);
        Json lv = Json::MakeObject();
        for (const auto& [id, p] : levels)
        {
            Json pj = Json::MakeObject();
            pj.Set("completed", p.completed);
            pj.Set("bestTime", p.bestTime);
            pj.Set("bestScore", p.bestScore);
            lv.Set(id, std::move(pj));
        }
        j.Set("levels", std::move(lv));
        return j.SaveFile(path, nullptr);
    }
}

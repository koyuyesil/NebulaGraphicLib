#include "CaptureSession.h"

#include "../../Engine/Assets/ImageWriter.h"
#include "../../Engine/Control/VehicleControl.h"
#include "../../Engine/Scene/Scene.h"
#include "../../Engine/Vehicle/VehicleDynamics.h"
#include "SkyTelemetry.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>

namespace NebulaApp
{
    namespace fs = std::filesystem;

    namespace
    {
        Json Vec(const double* v, int n)
        {
            Json a = Json::MakeArray();
            for (int i = 0; i < n; ++i) a.Push(v[i]);
            return a;
        }
    }

    bool CaptureScenario::Load(const std::string& utf8Path, std::string* error)
    {
        Json j;
        if (!Json::LoadFile(utf8Path, j, error)) return false;
        if (name.empty()) name = fs::u8path(utf8Path).stem().u8string();
        return FromJson(j, error);
    }

    bool CaptureScenario::FromJson(const Json& j, std::string* error)
    {
        if (!j.IsObject()) { if (error) *error = "senaryo bir JSON nesnesi olmalı"; return false; }
        name = j["name"].AsString(name);
        scene = j["scene"].AsString(scene);
        output = j["output"].AsString(output.empty() ? std::string("captures/") + name : output);
        sensor = j["sensor"].AsString(sensor);
        toneMapper = j["toneMapper"].AsString(toneMapper);
        hud = j["hud"].AsBool(hud);
        profile = j["profile"].AsBool(profile);
        if (j.Has("exposureEv")) { hasExposureEv = true; exposureEv = j["exposureEv"].AsNumber(0.0); }
        if (j.Has("bloom")) bloom = j["bloom"].AsBool(true) ? 1 : 0;
        if (j.Has("glare")) glare = j["glare"].AsBool(true) ? 1 : 0;
        if (j.Has("antialiasing")) antialiasing = j["antialiasing"].AsBool(true) ? 1 : 0;
        clouds = j["clouds"].AsString(clouds);
        orbitDisplay = j["orbitDisplay"].AsString(orbitDisplay);
        displayRange = j["displayRange"].AsString(displayRange);
        continueAt = j["continueAt"].AsNumber(continueAt);
        width = static_cast<uint32_t>(j["width"].AsNumber(width));
        height = static_cast<uint32_t>(j["height"].AsNumber(height));
        step = std::clamp(j["step"].AsNumber(step), 1e-3, 0.1);
        liveStep = std::clamp(j["liveStep"].AsNumber(liveStep), 1e-3, 0.1);
        settleFrames = std::max(1, static_cast<int>(j["settleFrames"].AsNumber(settleFrames)));
        exposureStep = static_cast<float>(j["exposureStep"].AsNumber(exposureStep));
        hdr = j["hdr"].AsBool(hdr);
        input.clear();
        for (const Json& k : j["input"].Items())
        {
            KeyHold h;
            h.vk = std::clamp(static_cast<int>(k["vk"].AsNumber(0.0)), 0, 255);
            h.from = k["from"].AsNumber(0.0);
            h.to = k["to"].AsNumber(h.from);
            input.push_back(h);
        }
        shots.clear();
        if (j.Has("shots") && j["shots"].IsArray())
        {
            int index = 0;
            for (const Json& s : j["shots"].Items())
            {
                CaptureShot shot;
                char fallback[32];
                std::snprintf(fallback, sizeof(fallback), "shot%03d", index++);
                shot.name = s["name"].AsString(fallback);
                shot.time = s["time"].AsNumber(0.0);
                shot.lead = std::max(0.0, s["lead"].AsNumber(1.0));
                shot.settleFrames = static_cast<int>(s["settleFrames"].AsNumber(-1));
                shot.sensor = s["sensor"].AsString("");
                if (s.Has("camera") && s["camera"].IsObject())
                {
                    const Json& c = s["camera"];
                    shot.camera.set = true;
                    shot.camera.yawDeg = static_cast<float>(c["yaw"].AsNumber(0.0));
                    shot.camera.pitchDeg = static_cast<float>(c["pitch"].AsNumber(0.0));
                    shot.camera.distance = static_cast<float>(c["distance"].AsNumber(0.0));
                    shot.camera.fovDeg = static_cast<float>(c["fov"].AsNumber(0.0));
                    shot.camera.target = c["target"].AsString("");
                }
                if (s.Has("site") && s["site"].IsObject())
                {
                    const Json& g = s["site"];
                    shot.site.set = true;
                    shot.site.latitudeDeg = g["latitude"].AsNumber(0.0);
                    shot.site.longitudeDeg = g["longitude"].AsNumber(0.0);
                    shot.site.heightM = g["height"].AsNumber(2.0);
                    shot.site.label = g["label"].AsString("");
                    if (!ParseUtcToJulianDate(g["utc"].AsString(""), shot.site.utcJd))
                    {
                        if (error) *error = shot.name + ": site.utc okunamadı (YYYY-MM-DDTHH:MM:SSZ)";
                        return false;
                    }
                }
                shot.thrusterPreview = static_cast<int>(s["thrusterPreview"].AsNumber(-1.0));
                shot.pilotTarget = s["pilotTarget"].AsString("");
                if (s.Has("mapView")) shot.mapView = s["mapView"].AsBool(false) ? 1 : 0;
                shot.mapFocus = s["mapFocus"].AsString("");
                shot.mapCamera = s["mapCamera"].AsString("");
                shot.rescue = static_cast<int>(s["rescue"].AsNumber(0.0));
                if (s.Has("keyHelp")) shot.keyHelp = s["keyHelp"].AsBool(false) ? 1 : 0;
                if (s.Has("cockpit")) shot.cockpit = s["cockpit"].AsBool(false) ? 1 : 0;
                if (s.Has("du2")) shot.du2Page = int(s["du2"].AsNumber(0.0));
                if (s.Has("du3")) shot.du3Page = int(s["du3"].AsNumber(0.0));
                if (s.Has("look") && s["look"].IsObject())
                {
                    const Json& l = s["look"];
                    shot.look.set = true;
                    shot.look.azimuthDeg = l["azimuth"].AsNumber(0.0);
                    shot.look.altitudeDeg = l["altitude"].AsNumber(0.0);
                    shot.look.body = l["body"].AsString("");
                }
                if (!shot.camera.set && (shot.look.set || s.Has("camera")))
                {
                    shot.camera.fovDeg = static_cast<float>(s["camera"]["fov"].AsNumber(0.0));
                }
                shots.push_back(shot);
            }
        }
        if (shots.empty()) { if (error) *error = "senaryoda çekim yok (shots)"; return false; }
        return true;
    }

    bool CaptureSession::Start(CaptureScenario scenario, const std::string& outputDirectory)
    {
        m_scenario = std::move(scenario);
        m_output = outputDirectory;
        m_shot = 0;
        m_failures = 0;
        m_grabPending = false;
        m_log.clear();
        std::error_code ec;
        fs::create_directories(fs::u8path(m_output), ec);
        // Önceki çalıştırmanın özeti silinir (çekim dosyaları üzerine yazılır).
        fs::remove(fs::u8path(m_output) / "manifest.jsonl", ec);
        m_phase = m_scenario.shots.empty() ? Phase::Done : Phase::FastForward;
        return m_phase != Phase::Done;
    }

    const CaptureShot* CaptureSession::CurrentShot() const
    {
        return Active() && m_shot < m_scenario.shots.size() ? &m_scenario.shots[m_shot] : nullptr;
    }

    CaptureSession::FrameDirective CaptureSession::BeginFrame(CaptureHost& host, double wallBudgetSeconds)
    {
        FrameDirective d;
        const CaptureShot* shot = CurrentShot();
        if (!shot) return d;

        if (m_phase == Phase::FastForward)
        {
            // Çizimsiz sabit adım: duvar saati bütçesi dolana dek (pencere yanıt vermeye devam eder).
            const double target = shot->time - shot->lead;
            const auto start = std::chrono::steady_clock::now();
            while (host.simulationTime() < target - 1e-9)
            {
                const double dt = std::min(m_scenario.step, target - host.simulationTime());
                host.step(std::max(dt, 1e-4));
                if (std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count() > wallBudgetSeconds) return d;
            }
            if (host.simulationTime() > shot->time + 1e-6)
                m_log.push_back(shot->name + ": istenen an (" + std::to_string(shot->time) + " s) geçmiş, şimdiki anda çekiliyor");
            host.applyShot(*shot);
            m_phase = Phase::Live;
        }
        if (m_phase == Phase::Live)
        {
            // Son 'lead' saniye çizerek, gerçek süreli adımlarla (pozlama ve takip kamerası doğal geçmişle gelir).
            const double remaining = shot->time - host.simulationTime();
            // Fizik saati sabit adımların toplamıdır: uzun koşuda ~1e-8 s yuvarlama birikir. O kadar küçük kalan kapatılmaya
            // çalışılırsa fizik adımı hiç dolmaz; bu yüzden pay 1e-6 s, en küçük güncelleme 1e-4 s.
            if (remaining > 1e-6)
            {
                const double dt = std::max(std::min(m_scenario.liveStep, remaining), 1e-4);
                host.step(dt);
                d.exposureDt = static_cast<float>(dt);
                return d;
            }
            m_phase = Phase::Settle;
            m_settle = 0;
        }
        if (m_phase == Phase::Settle)
        {
            // Donmuş an: pozlama uyumu hızlandırılmış süreyle yerleşir, arazi öbekleri kurulur.
            ++m_settle;
            d.exposureDt = m_scenario.exposureStep;
            const int need = shot->settleFrames > 0 ? shot->settleFrames : m_scenario.settleFrames;
            const bool idle = !host.streamingIdle || host.streamingIdle();
            if (!m_grabPending && m_settle >= need && (idle || m_settle >= need + 600))
            {
                d.grabAfterDraw = true;
                m_grabPending = true;
            }
        }
        return d;
    }

    void CaptureSession::EndFrame(CaptureHost& host)
    {
        if (!m_grabPending) return;
        m_grabPending = false;
        const CaptureShot& shot = m_scenario.shots[m_shot];
        std::vector<float> ldr, hdr;
        uint32_t w = 0, h = 0;
        Json telemetry = Json::MakeObject();
        const fs::path dir = fs::u8path(m_output);
        bool ok = host.grab && host.grab(shot, m_scenario.hdr, ldr, hdr, w, h, telemetry);
        std::string error;
        if (ok) ok = Nebula::ImageWriter::WritePng((dir / fs::u8path(shot.name + ".png")).u8string(), ldr, w, h, false, &error);
        if (ok && m_scenario.hdr && !hdr.empty())
            ok = Nebula::ImageWriter::WritePfm((dir / fs::u8path(shot.name + ".pfm")).u8string(), hdr, w, h, &error);
        if (ok)
        {
            Json files = Json::MakeObject();
            files.Set("image", shot.name + ".png");
            if (m_scenario.hdr && !hdr.empty()) files.Set("hdr", shot.name + ".pfm");
            Json record = Json::MakeObject();
            record.Set("scenario", m_scenario.name);
            record.Set("shot", shot.name);
            record.Set("requestedTime", shot.time);
            record.Set("width", w);
            record.Set("height", h);
            record.Set("files", files);
            for (const auto& [key, value] : telemetry.Members()) record.Set(key, value);
            ok = record.SaveFile((dir / fs::u8path(shot.name + ".json")).u8string(), &error);
            std::ofstream manifest(dir / "manifest.jsonl", std::ios::app | std::ios::binary);
            manifest << record.Dump(0) << "\n";
        }
        if (ok) m_log.push_back(shot.name + ": yazıldı");
        else { ++m_failures; m_log.push_back(shot.name + ": başarısız " + error); }
        NextShot(host);
    }

    void CaptureSession::NextShot(CaptureHost&)
    {
        ++m_shot;
        m_phase = m_shot < m_scenario.shots.size() ? Phase::FastForward : Phase::Done;
    }

    Json ObservationToJson(const Nebula::VehicleObservation& o)
    {
        Json j = Json::MakeObject();
        j.Set("time", o.time);
        j.Set("position", Vec(o.position, 3));
        j.Set("velocity", Vec(o.velocity, 3));
        j.Set("bodyToWorld", Vec(o.bodyToWorld, 9));
        j.Set("omega", Vec(o.omega, 3));
        j.Set("mass", o.mass);
        j.Set("fuel", o.fuel);
        j.Set("fuelFraction", o.fuelFraction);
        j.Set("deltaV", o.deltaV);
        j.Set("mainAccel", o.mainAccel);
        j.Set("throttle", o.throttle);
        j.Set("stagesAttached", o.stagesAttached);
        j.Set("attitudeMode", o.attitudeMode);
        if (o.hasOrbit)
        {
            Json orbit = Json::MakeObject();
            orbit.Set("altitude", o.altitude);
            orbit.Set("periapsisAltitude", o.periapsisAltitude);
            orbit.Set("apoapsisAltitude", o.apoapsisAltitude);
            orbit.Set("eccentricity", o.eccentricity);
            orbit.Set("inclinationDeg", o.inclinationDeg);
            orbit.Set("localUp", Vec(o.localUp, 3));
            j.Set("orbit", orbit);
        }
        if (o.hasInertial)
        {
            Json in = Json::MakeObject();
            in.Set("position", Vec(o.inertialPosition, 3));
            in.Set("velocity", Vec(o.inertialVelocity, 3));
            in.Set("sceneFromInertial", Vec(o.sceneFromInertial, 9));
            in.Set("centerGm", o.centerGm);
            in.Set("centerPole", Vec(o.centerPole, 3));
            j.Set("inertial", in);
        }
        if (o.hasAir)
        {
            Json air = Json::MakeObject();
            air.Set("altitude", o.airAltitude);
            air.Set("pressure", o.airPressure);
            air.Set("density", o.airDensity);
            air.Set("mach", o.mach);
            air.Set("dynamicPressure", o.dynamicPressure);
            air.Set("velocity", Vec(o.airVelocity, 3));
            j.Set("air", air);
        }
        j.Set("engineThrust", o.engineThrust);
        j.Set("engineMassFlow", o.engineMassFlow);
        j.Set("boosterAttached", o.boosterAttached);
        j.Set("boosterFuel", o.boosterFuel);
        j.Set("timeWarp", o.timeWarp);
        return j;
    }

    Json FreeStagesToJson(const Nebula::Scene& scene, const Nebula::Entity& vehicle)
    {
        Json list = Json::MakeArray();
        if (!vehicle.vehicle || !vehicle.rigidBody) return list;
        double R[9];
        Nebula::VehicleDynamics::BodyToWorld(vehicle.vehicle->state, R);
        for (const Nebula::FreeStageState& fs : vehicle.vehicle->freeStages)
        {
            const Nebula::StageSpec& st = vehicle.vehicle->spec.stages[fs.stage];
            const Nebula::Entity* s = nullptr;
            for (const Nebula::Entity& e : scene.Entities()) if (e.name == st.entity) { s = &e; break; }
            if (!s || !s->rigidBody) continue;
            const double d[3] = { s->transform.position.x - vehicle.transform.position.x, s->transform.position.y - vehicle.transform.position.y,
                s->transform.position.z - vehicle.transform.position.z };
            double body[3];   // Rᵀ d
            for (int k = 0; k < 3; ++k) body[k] = R[k] * d[0] + R[3 + k] * d[1] + R[6 + k] * d[2];
            Json j = Json::MakeObject();
            j.Set("name", st.entity);
            j.Set("mass", s->rigidBody->mass);
            j.Set("distance", std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]));
            j.Set("axial", body[1]);
            j.Set("lateral", std::hypot(body[0], body[2]));
            Json rv = Json::MakeArray();
            for (int k = 0; k < 3; ++k) rv.Push(s->rigidBody->velocity[k] - vehicle.rigidBody->velocity[k]);
            j.Set("relativeVelocity", rv);
            Json w = Json::MakeArray();
            for (int k = 0; k < 3; ++k) w.Push(fs.omega[k]);
            j.Set("omega", w);
            j.Set("separationBurnLeft", std::max(fs.burnLeft, 0.0));
            j.Set("clearOfParent", fs.clearOfParent);
            j.Set("contacts", fs.contacts);
            j.Set("maxContactImpulse", fs.contactImpulse);
            list.Push(j);
        }
        return list;
    }
}

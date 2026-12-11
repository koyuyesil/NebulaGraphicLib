#include "SceneSerializer.h"

#include <cstdio>
#include <fstream>
#include <sstream>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Nebula
{
    namespace
    {
        constexpr int FormatVersion = 1;

        std::string Number(double v)
        {
            char buffer[40];
            std::snprintf(buffer, sizeof(buffer), "%.17g", v);
            return buffer;
        }

        // Tırnaklı dize: " ve \ kaçışlanır.
        std::string Quote(const std::string& s)
        {
            std::string out = "\"";
            for (char c : s)
            {
                if (c == '"' || c == '\\') out += '\\';
                if (c == '\n') { out += "\\n"; continue; }
                out += c;
            }
            out += '"';
            return out;
        }

        bool ReadQuoted(std::istringstream& in, std::string& out)
        {
            in >> std::ws;
            if (in.get() != '"') return false;
            out.clear();
            for (int c = in.get(); c != EOF; c = in.get())
            {
                if (c == '"') return true;
                if (c == '\\')
                {
                    const int next = in.get();
                    if (next == EOF) return false;
                    out += next == 'n' ? '\n' : static_cast<char>(next);
                    continue;
                }
                out += static_cast<char>(c);
            }
            return false;
        }

        const char* ModeKey(SimulationMode m) { return m == SimulationMode::Game ? "Game" : "Physics"; }
        const char* ShapeKey(ColliderShape s) { return s == ColliderShape::Plane ? "Plane" : "Sphere"; }

#if defined(_WIN32)
        std::wstring Widen(const std::string& utf8)
        {
            if (utf8.empty()) return {};
            const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
            std::wstring w(static_cast<size_t>(n), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), w.data(), n);
            return w;
        }
#endif
    }

    std::string SceneSerializer::ToText(const Scene& scene)
    {
        std::ostringstream o;
        const SceneEnvironment& env = scene.environment;
        o << "NebulaScene " << FormatVersion << "\n";
        o << "name " << Quote(scene.name) << "\n";
        o << "environment\n";
        o << "  background " << Number(env.background[0]) << " " << Number(env.background[1]) << " " << Number(env.background[2]) << "\n";
        o << "  grid " << env.showGrid << " " << Number(env.gridHeight) << " " << env.gridFollowsCamera << " " << env.showSelectionAxes << "\n";
        o << "  mode " << ModeKey(env.mode) << "\n";
        o << "  gravity " << Number(env.gravity[0]) << " " << Number(env.gravity[1]) << " " << Number(env.gravity[2]) << "\n";
        o << "  mutualGravity " << env.mutualGravity << "\n";
        o << "  time " << Number(env.fixedTimeStep) << " " << Number(env.timeScale) << " " << env.maxSubSteps << "\n";
        o << "  restitution " << Number(env.restitution) << "\n";
        o << "  gameSolver " << env.solverIterations << " " << Number(env.baumgarte) << " " << Number(env.penetrationSlop) << " "
          << Number(env.restitutionThreshold) << "\n";
        o << "end\n";

        for (const Entity& e : scene.Entities())
        {
            o << "entity " << Quote(e.name) << " " << e.id << "\n";
            o << "  active " << e.active << "\n";
            const TransformComponent& t = e.transform;
            o << "  transform " << Number(t.position.x) << " " << Number(t.position.y) << " " << Number(t.position.z) << " "
              << Number(t.rotationDeg.x) << " " << Number(t.rotationDeg.y) << " " << Number(t.rotationDeg.z) << " "
              << Number(t.scale.x) << " " << Number(t.scale.y) << " " << Number(t.scale.z) << "\n";
            if (e.meshRenderer)
            {
                const MeshRendererComponent& mr = *e.meshRenderer;
                o << "  mesh " << Quote(mr.mesh) << " " << mr.visible << "\n";
                if (mr.useColor) o << "  color " << Number(mr.color[0]) << " " << Number(mr.color[1]) << " " << Number(mr.color[2]) << "\n";
            }
            if (e.rigidBody)
            {
                const RigidBodyComponent& rb = *e.rigidBody;
                // Fizik konumu Transform ile eşleşiyorsa double değer yazılır; dışarıdan değiştirilmişse Transform geçerlidir.
                const bool synced = rb.simSynced && rb.writtenPosition.x == t.position.x && rb.writtenPosition.y == t.position.y &&
                    rb.writtenPosition.z == t.position.z;
                const double x = synced ? rb.simPosition[0] : t.position.x;
                const double y = synced ? rb.simPosition[1] : t.position.y;
                const double z = synced ? rb.simPosition[2] : t.position.z;
                o << "  rigidbody " << Number(rb.mass) << " " << Number(rb.velocity[0]) << " " << Number(rb.velocity[1]) << " "
                  << Number(rb.velocity[2]) << " " << Number(x) << " " << Number(y) << " " << Number(z) << " "
                  << rb.useGravity << " " << rb.mutualGravity << " " << rb.kinematic << "\n";
                if (rb.drag != 0.0) o << "  drag " << Number(rb.drag) << "\n";
            }
            if (e.collider)
            {
                const ColliderComponent& c = *e.collider;
                o << "  collider " << ShapeKey(c.shape) << " " << Number(c.radius) << " " << Number(c.restitution) << " " << Number(c.friction) << "\n";
            }
            if (e.rotator)
            {
                const RotatorComponent& r = *e.rotator;
                o << "  rotator " << Number(r.degreesPerSecond.x) << " " << Number(r.degreesPerSecond.y) << " " << Number(r.degreesPerSecond.z)
                  << " " << r.enabled << "\n";
            }
            if (e.trail)
            {
                const TrailComponent& tr = *e.trail;
                o << "  trail " << tr.maxPoints << " " << Number(tr.minSpacing) << " " << Number(tr.color[0]) << " " << Number(tr.color[1]) << " "
                  << Number(tr.color[2]) << " " << Number(tr.color[3]) << "\n";
            }
            if (e.playerController)
            {
                const PlayerControllerComponent& pc = *e.playerController;
                o << "  player " << Number(pc.moveForce) << " " << Number(pc.jumpImpulse) << " " << Number(pc.respawnHeight) << " "
                  << pc.cameraFollows << " " << pc.enabled << "\n";
            }
            if (e.script) o << "  script " << Quote(e.script->className) << " " << e.script->enabled << "\n";
            if (e.pickup) o << "  pickup " << e.pickup->value << " " << Number(e.pickup->radius) << "\n";
            o << "end\n";
        }
        return o.str();
    }

    bool SceneSerializer::FromText(Scene& scene, const std::string& text, std::string* error)
    {
        auto fail = [&](const std::string& message, int line) {
            if (error) *error = "Satır " + std::to_string(line) + ": " + message;
            return false;
        };

        std::istringstream file(text);
        std::string line;
        int lineNumber = 0;
        if (!std::getline(file, line)) return fail("dosya boş", 0);
        ++lineNumber;
        {
            std::istringstream in(line);
            std::string magic;
            int version = 0;
            in >> magic >> version;
            if (magic != "NebulaScene") return fail("NebulaScene başlığı yok", lineNumber);
            if (version > FormatVersion) return fail("dosya daha yeni bir sürümle yazılmış (" + std::to_string(version) + ")", lineNumber);
        }

        Scene loaded;
        Entity* current = nullptr;
        bool inEnvironment = false;
        SceneEnvironment& env = loaded.environment;
        while (std::getline(file, line))
        {
            ++lineNumber;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::istringstream in(line);
            std::string key;
            if (!(in >> key)) continue;

            if (key == "end") { current = nullptr; inEnvironment = false; continue; }
            if (key == "name" && !current && !inEnvironment)
            {
                if (!ReadQuoted(in, loaded.name)) return fail("sahne adı okunamadı", lineNumber);
                continue;
            }
            if (key == "environment") { inEnvironment = true; continue; }
            if (key == "entity")
            {
                std::string name;
                if (!ReadQuoted(in, name)) return fail("nesne adı okunamadı", lineNumber);
                EntityId id = InvalidEntity;
                if (!(in >> id)) id = InvalidEntity; // eski dosyalarda kimlik yok: yeni atanır
                current = &loaded.CreateEntityWithId(name, id);
                continue;
            }

            bool ok = true;
            if (inEnvironment)
            {
                if (key == "background") ok = static_cast<bool>(in >> env.background[0] >> env.background[1] >> env.background[2]);
                else if (key == "grid") ok = static_cast<bool>(in >> env.showGrid >> env.gridHeight >> env.gridFollowsCamera >> env.showSelectionAxes);
                else if (key == "mode") { std::string m; ok = static_cast<bool>(in >> m); env.mode = m == "Game" ? SimulationMode::Game : SimulationMode::Physics; }
                else if (key == "gravity") ok = static_cast<bool>(in >> env.gravity[0] >> env.gravity[1] >> env.gravity[2]);
                else if (key == "mutualGravity") ok = static_cast<bool>(in >> env.mutualGravity);
                else if (key == "time") ok = static_cast<bool>(in >> env.fixedTimeStep >> env.timeScale >> env.maxSubSteps);
                else if (key == "restitution") ok = static_cast<bool>(in >> env.restitution);
                else if (key == "gameSolver") ok = static_cast<bool>(in >> env.solverIterations >> env.baumgarte >> env.penetrationSlop >> env.restitutionThreshold);
            }
            else if (current)
            {
                Entity& e = *current;
                if (key == "active") ok = static_cast<bool>(in >> e.active);
                else if (key == "transform")
                {
                    TransformComponent& t = e.transform;
                    ok = static_cast<bool>(in >> t.position.x >> t.position.y >> t.position.z >> t.rotationDeg.x >> t.rotationDeg.y >> t.rotationDeg.z
                        >> t.scale.x >> t.scale.y >> t.scale.z);
                }
                else if (key == "mesh")
                {
                    MeshRendererComponent mr;
                    ok = ReadQuoted(in, mr.mesh) && static_cast<bool>(in >> mr.visible);
                    e.meshRenderer = mr;
                }
                else if (key == "color" && e.meshRenderer)
                {
                    MeshRendererComponent& mr = *e.meshRenderer;
                    ok = static_cast<bool>(in >> mr.color[0] >> mr.color[1] >> mr.color[2]);
                    mr.useColor = true;
                }
                else if (key == "drag" && e.rigidBody) ok = static_cast<bool>(in >> e.rigidBody->drag);
                else if (key == "player")
                {
                    PlayerControllerComponent pc;
                    ok = static_cast<bool>(in >> pc.moveForce >> pc.jumpImpulse >> pc.respawnHeight >> pc.cameraFollows >> pc.enabled);
                    e.playerController = pc;
                }
                else if (key == "script")
                {
                    ScriptComponent sc;
                    ok = ReadQuoted(in, sc.className) && static_cast<bool>(in >> sc.enabled);
                    e.script = sc;
                }
                else if (key == "pickup")
                {
                    PickupComponent pk;
                    ok = static_cast<bool>(in >> pk.value >> pk.radius);
                    e.pickup = pk;
                }
                else if (key == "rigidbody")
                {
                    RigidBodyComponent rb;
                    ok = static_cast<bool>(in >> rb.mass >> rb.velocity[0] >> rb.velocity[1] >> rb.velocity[2] >> rb.simPosition[0] >> rb.simPosition[1]
                        >> rb.simPosition[2] >> rb.useGravity >> rb.mutualGravity >> rb.kinematic);
                    // Fizik, Transform değişmediği sürece double konumdan devam eder.
                    rb.writtenPosition = e.transform.position;
                    rb.simSynced = true;
                    e.rigidBody = rb;
                }
                else if (key == "collider")
                {
                    ColliderComponent c;
                    std::string shape;
                    ok = static_cast<bool>(in >> shape >> c.radius >> c.restitution >> c.friction);
                    c.shape = shape == "Plane" ? ColliderShape::Plane : ColliderShape::Sphere;
                    e.collider = c;
                }
                else if (key == "rotator")
                {
                    RotatorComponent r;
                    ok = static_cast<bool>(in >> r.degreesPerSecond.x >> r.degreesPerSecond.y >> r.degreesPerSecond.z >> r.enabled);
                    e.rotator = r;
                }
                else if (key == "trail")
                {
                    TrailComponent tr;
                    ok = static_cast<bool>(in >> tr.maxPoints >> tr.minSpacing >> tr.color[0] >> tr.color[1] >> tr.color[2] >> tr.color[3]);
                    e.trail = tr;
                }
            }
            if (!ok) return fail("'" + key + "' satırı okunamadı", lineNumber);
        }
        scene = std::move(loaded);
        return true;
    }

    bool SceneSerializer::Save(const Scene& scene, const std::string& path, std::string* error)
    {
#if defined(_WIN32)
        std::ofstream out(Widen(path), std::ios::binary);
#else
        std::ofstream out(path, std::ios::binary);
#endif
        if (!out)
        {
            if (error) *error = "Dosya yazılamadı: " + path;
            return false;
        }
        out << ToText(scene);
        return static_cast<bool>(out);
    }

    bool SceneSerializer::Load(Scene& scene, const std::string& path, std::string* error)
    {
#if defined(_WIN32)
        std::ifstream in(Widen(path), std::ios::binary);
#else
        std::ifstream in(path, std::ios::binary);
#endif
        if (!in)
        {
            if (error) *error = "Dosya açılamadı: " + path;
            return false;
        }
        std::ostringstream buffer;
        buffer << in.rdbuf();
        return FromText(scene, buffer.str(), error);
    }
}

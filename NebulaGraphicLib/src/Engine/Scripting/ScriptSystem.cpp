#include "ScriptSystem.h"

#include "../Audio/GameAudio.h"
#include "../Gameplay/GameplaySystem.h"
#include "../Physics/PhysicsWorld.h"
#include "../Vehicle/PilotAssist.h"
#include "../Vehicle/Pwpf.h"
#include "../Vehicle/Thrusters.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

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
        using ApiVersionFn = uint32_t (*)();
        using ClassCountFn = int (*)();
        using ClassNameFn = const char* (*)(int);
        using CreateFn = Scripting::Script* (*)(int);
        using DestroyFn = void (*)(Scripting::Script*);

        // Betik çağrısı yapılandırılmış özel durum işleme (SEH) altında: erişim ihlali ve betikten kaçan C++ istisnası
        // (MSVC'de SEH istisnasıdır) yakalanır. __try içeren işlevde yıkıcılı nesne olamaz; bu yüzden ayrı ve yalındır.
        // what: 0 OnCreate, 1 OnUpdate, 2 OnDestroy, 3 OnCollision, 4 OnTriggerEnter, 5 OnLateUpdate
        void Invoke(Scripting::Script* script, int what, float deltaSeconds, const Scripting::EntityRef& other, float speed)
        {
            switch (what)
            {
            case 0: script->OnCreate(); break;
            case 1: script->OnUpdate(deltaSeconds); break;
            case 2: script->OnDestroy(); break;
            case 3: script->OnCollision(other, speed); break;
            case 4: script->OnTriggerEnter(other); break;
            default: script->OnLateUpdate(deltaSeconds); break;
            }
        }

        unsigned long GuardedCall(Scripting::Script* script, int what, float deltaSeconds, const Scripting::EntityRef& other, float speed)
        {
#if defined(_MSC_VER)
            __try
            {
                Invoke(script, what, deltaSeconds, other, speed);
                return 0;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return GetExceptionCode();
            }
#else
            Invoke(script, what, deltaSeconds, other, speed);
            return 0;
#endif
        }

        const char* PhaseName(int what)
        {
            static const char* const names[] = { "OnCreate", "OnUpdate", "OnDestroy", "OnCollision", "OnTriggerEnter", "OnLateUpdate" };
            return what >= 0 && what < 6 ? names[what] : "?";
        }

#if defined(_WIN32)
        std::wstring Widen(const std::string& s)
        {
            const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
            std::wstring w(static_cast<size_t>(n > 0 ? n - 1 : 0), L'\0');
            if (n > 1) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w.data(), n);
            return w;
        }
#endif
    }

    ScriptSystem::ScriptSystem() { BuildHost(); }

    ScriptSystem::~ScriptSystem() { UnloadModule(); }

    void ScriptSystem::AddLog(const std::string& text, bool error)
    {
        m_log.push_back({ m_time, text, error });
        if (m_log.size() > MaxLogEntries) m_log.erase(m_log.begin(), m_log.begin() + static_cast<std::ptrdiff_t>(m_log.size() - MaxLogEntries));
    }

    bool ScriptSystem::HasClass(const std::string& name) const
    {
        return std::find(m_classes.begin(), m_classes.end(), name) != m_classes.end();
    }

    void ScriptSystem::BuildHost()
    {
        m_host.apiVersion = NEBULA_SCRIPT_API_VERSION;
        m_host.context = this;
        m_host.findEntity = &HFind;
        m_host.createEntity = &HCreate;
        m_host.destroyEntity = &HDestroy;
        m_host.isValid = &HValid;
        m_host.getName = &HName;
        m_host.isActive = &HIsActive;
        m_host.setActive = &HSetActive;
        m_host.getPosition = &HGetPos;
        m_host.setPosition = &HSetPos;
        m_host.getRotation = &HGetRot;
        m_host.setRotation = &HSetRot;
        m_host.getScale = &HGetScale;
        m_host.setScale = &HSetScale;
        m_host.hasRigidBody = &HHasBody;
        m_host.getMass = &HMass;
        m_host.getVelocity = &HGetVel;
        m_host.setVelocity = &HSetVel;
        m_host.addForce = &HForce;
        m_host.addImpulse = &HImpulse;
        m_host.addRigidBody = &HAddBody;
        m_host.addCollider = &HAddCollider;
        m_host.setColor = &HColor;
        m_host.setMesh = &HMesh;
        m_host.isKeyDown = &HKeyDown;
        m_host.isKeyPressed = &HKeyPressed;
        m_host.time = &HTime;
        m_host.log = &HLog;
        m_host.addScore = &HAddScore;
        m_host.score = &HScore;
        m_host.setMass = &HSetMass;
        m_host.getGravity = &HGetGravity;
        m_host.setGravity = &HSetGravity;
        m_host.raycast = &HRaycast;
        m_host.gamepadAxis = &HPadAxis;
        m_host.gamepadDown = &HPadDown;
        m_host.gamepadPressed = &HPadPressed;
        m_host.gamepadConnected = &HPadConnected;
        m_host.hudText = &HHudText;
        m_host.hudBar = &HHudBar;
        m_host.finishLevel = &HFinish;
        m_host.setCameraTarget = &HCameraTarget;
        m_host.playNote = &HPlayNote;
        m_host.startTone = &HStartTone;
        m_host.stopTone = &HStopTone;
        m_host.playSound = &HPlaySound;
        m_host.setEmissive = &HEmissive;
        m_host.setCameraView = &HCameraView;
        m_host.getCameraFree = &HGetCameraFree;
        m_host.setCameraFree = &HSetCameraFree;
        m_host.isDeveloperMode = &HDeveloperMode;
        m_host.setPilotVehicle = &HSetPilotVehicle;
        m_host.getTarget = &HGetTarget;
        m_host.setTarget = &HSetTarget;
        m_host.getAttitudeMode = &HGetAttitudeMode;
        m_host.setAttitudeMode = &HSetAttitudeMode;
        m_host.attitudeOverride = &HAttitudeOverride;
        m_host.attitudeControl = &HAttitudeControl;
        m_host.targetState = &HTargetState;
        m_host.orbitState = &HOrbitState;
        m_host.planState = &HPlanState;
        m_host.makePlan = &HMakePlan;
        m_host.clearPlan = &HClearPlan;
        m_host.getPositionD = &HGetPositionD;
        m_host.setPositionD = &HSetPositionD;
        m_host.rendezvousStart = &HRendezvousStart;
        m_host.rendezvousStop = &HRendezvousStop;
        m_host.rendezvousState = &HRendezvousState;
        m_host.getCockpitView = &HGetCockpitView;
        m_host.setCockpitView = &HSetCockpitView;
        m_host.selectThrusters = &HSelectThrusters;
        m_host.setThrusterGroup = &HSetThrusterGroup;
        m_host.setVehicleLimits = &HSetVehicleLimits;
        m_host.setManeuverAssist = &HSetManeuverAssist;
        m_host.getManeuverAssist = &HGetManeuverAssist;
        m_host.tunnelScore = &HTunnelScore;
        m_host.pwpfModulate = &HPwpfModulate;
        m_host.flybyState = &HFlybyState;
    }

    bool ScriptSystem::LoadModule(const std::string& dllPath, std::string* error)
    {
#if defined(_WIN32)
        UnloadModule();
        HMODULE module = LoadLibraryW(Widen(dllPath).c_str());
        if (!module)
        {
            if (error) *error = "DLL yüklenemedi (" + std::to_string(GetLastError()) + "): " + dllPath;
            return false;
        }
        auto version = reinterpret_cast<ApiVersionFn>(GetProcAddress(module, "NebulaScript_ApiVersion"));
        auto count = reinterpret_cast<ClassCountFn>(GetProcAddress(module, "NebulaScript_ClassCount"));
        auto name = reinterpret_cast<ClassNameFn>(GetProcAddress(module, "NebulaScript_ClassName"));
        auto create = reinterpret_cast<CreateFn>(GetProcAddress(module, "NebulaScript_Create"));
        auto destroy = reinterpret_cast<DestroyFn>(GetProcAddress(module, "NebulaScript_Destroy"));
        if (!version || !count || !name || !create || !destroy)
        {
            FreeLibrary(module);
            if (error) *error = "DLL bir Nebula betik modülü değil (dışa aktarılan işlevler eksik).";
            return false;
        }
        if (version() != NEBULA_SCRIPT_API_VERSION)
        {
            FreeLibrary(module);
            if (error) *error = "Betik API sürümü uyuşmuyor: DLL " + std::to_string(version()) + ", motor " + std::to_string(NEBULA_SCRIPT_API_VERSION);
            return false;
        }
        m_module = module;
        m_modulePath = dllPath;
        m_createFn = reinterpret_cast<void*>(create);
        m_destroyFn = reinterpret_cast<void*>(destroy);
        m_classes.clear();
        for (int i = 0, n = count(); i < n; ++i)
            if (const char* c = name(i)) m_classes.push_back(c);
        m_warned.clear();
        ++m_generation;
        return true;
#else
        (void)dllPath;
        if (error) *error = "Betik modülleri yalnız Windows'ta destekleniyor.";
        return false;
#endif
    }

    void ScriptSystem::UnloadModule()
    {
        // Örnekler DLL'in kodunu (sanal tablo) kullanır: DLL boşaltılmadan önce yok edilmeleri gerekir.
        // Sahneye erişen OnDestroy için çağıran önce StopAll(&sahne) çağırmalıdır; burada sahne verilmez.
        StopAll(nullptr);
#if defined(_WIN32)
        if (m_module) FreeLibrary(static_cast<HMODULE>(m_module));
#endif
        m_module = nullptr;
        m_createFn = m_destroyFn = nullptr;
        m_classes.clear();
        m_modulePath.clear();
    }

    bool ScriptSystem::Call(Instance& instance, int what, float deltaSeconds, NebulaEntity other, float speed)
    {
        if (!instance.script || instance.faulted) return false;
        const unsigned long code = GuardedCall(instance.script, what, deltaSeconds, Scripting::EntityRef(&m_host, other), speed);
        if (code == 0) return true;
        instance.faulted = true;
        char message[256];
        std::snprintf(message, sizeof(message), "%s::%s çöktü (özel durum 0x%08lX), nesne %u: betik durduruldu.", instance.className.c_str(),
            PhaseName(what), code, instance.entity);
        AddLog(message, true);
        return false;
    }

    void ScriptSystem::DestroyInstance(Instance& instance)
    {
        if (instance.script)
        {
            if (instance.created) Call(instance, 2, 0.0f);
            if (m_destroyFn) reinterpret_cast<DestroyFn>(m_destroyFn)(instance.script);
        }
        instance.script = nullptr;
    }

    void ScriptSystem::StopAll(Scene* scene)
    {
        m_forecaster.Reset();
        Scene* previous = m_scene;
        m_scene = scene;
        for (Instance& i : m_instances) DestroyInstance(i);
        m_instances.clear();
        m_pendingDestroy.clear();
        m_hud.clear();
        if (m_audio) m_audio->StopAllTones();
        m_scene = previous;
    }

    void ScriptSystem::Update(Scene& scene, const ScriptInputState& input, double time, float deltaSeconds, GameplaySystem* gameplay)
    {
        m_scene = &scene;
        m_input = &input;
        m_time = time;
        m_gameplay = gameplay;
        m_hud.clear();   // betikler HUD'ı her karede yeniden yazar

        // 1) Nesnesi silinmiş, etkisizleşmiş veya betiği değişmiş örnekleri kaldır.
        for (Instance& i : m_instances)
        {
            const Entity* e = scene.Find(i.entity);
            const bool keep = e && e->active && e->script && e->script->enabled && e->script->className == i.className;
            if (!keep) DestroyInstance(i);
        }
        m_instances.erase(std::remove_if(m_instances.begin(), m_instances.end(), [](const Instance& i) { return i.script == nullptr; }),
            m_instances.end());

        // 2) Yeni örnekler. Nesne listesi betik çağrılarında değişebilir (Create/Destroy): kimlikler önce toplanır.
        if (m_module)
        {
            std::vector<std::pair<EntityId, std::string>> wanted;
            for (const Entity& e : scene.Entities())
                if (e.active && e.script && e.script->enabled && !e.script->className.empty()) wanted.emplace_back(e.id, e.script->className);
            for (const auto& [id, className] : wanted)
            {
                const bool exists = std::any_of(m_instances.begin(), m_instances.end(),
                    [&](const Instance& i) { return i.entity == id && i.className == className; });
                if (exists) continue;
                const auto it = std::find(m_classes.begin(), m_classes.end(), className);
                if (it == m_classes.end())
                {
                    if (std::find(m_warned.begin(), m_warned.end(), className) == m_warned.end())
                    {
                        m_warned.push_back(className);
                        AddLog("Betik sınıfı bulunamadı: '" + className + "' (Kod penceresinde derleyin veya adı düzeltin).", true);
                    }
                    continue;
                }
                Instance instance;
                instance.entity = id;
                instance.className = className;
                instance.script = reinterpret_cast<CreateFn>(m_createFn)(static_cast<int>(it - m_classes.begin()));
                if (!instance.script) continue;
                instance.script->m_host = &m_host;
                instance.script->m_self = id;
                m_instances.push_back(instance);
            }
        }
        else
        {
            for (const Entity& e : scene.Entities())
            {
                if (!e.active || !e.script || !e.script->enabled) continue;
                if (std::find(m_warned.begin(), m_warned.end(), std::string("<modül>")) == m_warned.end())
                {
                    m_warned.push_back("<modül>");
                    AddLog("Sahnede betik var ama betikler derlenmemiş (Kod → Derle, Ctrl+B).", true);
                }
                break;
            }
        }

        // 3) OnCreate (ilk kare) ve OnUpdate. Çağrılar sırasında m_instances büyümez (yeni nesneler sonraki karede).
        const size_t count = m_instances.size();
        for (size_t k = 0; k < count; ++k)
        {
            Instance& i = m_instances[k];
            if (i.faulted) continue;
            if (!i.created)
            {
                i.created = true;
                if (!Call(m_instances[k], 0, 0.0f)) continue;
            }
            Call(m_instances[k], 1, deltaSeconds);
        }
        ProcessPendingDestroys();
        // Sahne işaretçisi yalnız bu çağrı boyunca geçerlidir (StopAll kendi sahnesini alır).
        m_scene = nullptr;
        m_input = nullptr;
    }

    void ScriptSystem::PostPhysics(Scene& scene, const std::vector<ContactEvent>& contacts, const std::vector<TriggerEvent>& triggers,
        GameplaySystem* gameplay, float deltaSeconds)
    {
        if (m_instances.empty()) return;
        m_scene = &scene;
        m_gameplay = gameplay;
        auto deliver = [&](EntityId target, EntityId other, int what, float speed) {
            const size_t count = m_instances.size();
            for (size_t k = 0; k < count; ++k)
                if (m_instances[k].entity == target && m_instances[k].created) Call(m_instances[k], what, 0.0f, other, speed);
        };
        for (const ContactEvent& c : contacts)
        {
            deliver(c.a, c.b, 3, static_cast<float>(c.speed));
            deliver(c.b, c.a, 3, static_cast<float>(c.speed));
        }
        for (const TriggerEvent& t : triggers)
        {
            deliver(t.trigger, t.other, 4, 0.0f);
            deliver(t.other, t.trigger, 4, 0.0f);
        }
        const size_t count = m_instances.size();
        for (size_t k = 0; k < count; ++k)
            if (m_instances[k].created && !m_instances[k].faulted) Call(m_instances[k], 5, deltaSeconds);
        ProcessPendingDestroys();
        m_scene = nullptr;
    }

    void ScriptSystem::ProcessPendingDestroys()
    {
        if (!m_scene) return;
        // OnDestroy başka silme isteyebilir: kuyruk boşalana kadar.
        while (!m_pendingDestroy.empty())
        {
            const EntityId id = m_pendingDestroy.back();
            m_pendingDestroy.pop_back();
            for (Instance& i : m_instances)
                if (i.entity == id) DestroyInstance(i);
            m_instances.erase(std::remove_if(m_instances.begin(), m_instances.end(), [](const Instance& i) { return i.script == nullptr; }),
                m_instances.end());
            m_scene->Destroy(id);
        }
    }

    // ------------------------------------------------------------------------------------------------
    // NebulaHost

    Entity* ScriptSystem::Resolve(NebulaEntity id) const { return m_scene ? m_scene->Find(id) : nullptr; }

    namespace
    {
        ScriptSystem* Self(void* context) { return static_cast<ScriptSystem*>(context); }
        NebulaVec3 ToApi(const Geometry::Vec3& v) { return { v.x, v.y, v.z }; }
        Geometry::Vec3 FromApi(const NebulaVec3& v) { return { v.x, v.y, v.z }; }
        // Betik API'si float (ABI): konum okunurken double → float yuvarlanır (Ay'da ~0,1 m; yalnız betik tarafı).
        NebulaVec3 ToApi(const Geometry::DVec3& v) { return { static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z) }; }
    }

    NebulaEntity ScriptSystem::HFind(void* c, const char* name)
    {
        ScriptSystem* s = Self(c);
        if (!s->m_scene || !name) return 0;
        for (const Entity& e : s->m_scene->Entities())
            if (e.active && e.name == name) return e.id;
        return 0;
    }

    NebulaEntity ScriptSystem::HCreate(void* c, const char* name, const char* mesh)
    {
        ScriptSystem* s = Self(c);
        if (!s->m_scene) return 0;
        Entity& e = s->m_scene->CreateEntity(name ? name : "");
        if (mesh && *mesh)
        {
            e.meshRenderer = MeshRendererComponent{};
            e.meshRenderer->mesh = mesh;
        }
        return e.id;
    }

    void ScriptSystem::HDestroy(void* c, NebulaEntity id)
    {
        ScriptSystem* s = Self(c);
        if (s->Resolve(id) && std::find(s->m_pendingDestroy.begin(), s->m_pendingDestroy.end(), id) == s->m_pendingDestroy.end())
            s->m_pendingDestroy.push_back(id);
    }

    int ScriptSystem::HValid(void* c, NebulaEntity id) { return Self(c)->Resolve(id) ? 1 : 0; }

    const char* ScriptSystem::HName(void* c, NebulaEntity id)
    {
        ScriptSystem* s = Self(c);
        const Entity* e = s->Resolve(id);
        s->m_nameBuffer = e ? e->name : std::string();
        return s->m_nameBuffer.c_str();
    }

    int ScriptSystem::HIsActive(void* c, NebulaEntity id) { const Entity* e = Self(c)->Resolve(id); return e && e->active ? 1 : 0; }
    void ScriptSystem::HSetActive(void* c, NebulaEntity id, int active) { if (Entity* e = Self(c)->Resolve(id)) e->active = active != 0; }

    NebulaVec3 ScriptSystem::HGetPos(void* c, NebulaEntity id) { const Entity* e = Self(c)->Resolve(id); return e ? ToApi(e->transform.position) : NebulaVec3{ 0, 0, 0 }; }
    void ScriptSystem::HSetPos(void* c, NebulaEntity id, NebulaVec3 v) { if (Entity* e = Self(c)->Resolve(id)) e->transform.position = FromApi(v); }
    NebulaVec3 ScriptSystem::HGetRot(void* c, NebulaEntity id) { const Entity* e = Self(c)->Resolve(id); return e ? ToApi(e->transform.rotationDeg) : NebulaVec3{ 0, 0, 0 }; }
    void ScriptSystem::HSetRot(void* c, NebulaEntity id, NebulaVec3 v) { if (Entity* e = Self(c)->Resolve(id)) e->transform.rotationDeg = FromApi(v); }
    NebulaVec3 ScriptSystem::HGetScale(void* c, NebulaEntity id) { const Entity* e = Self(c)->Resolve(id); return e ? ToApi(e->transform.scale) : NebulaVec3{ 1, 1, 1 }; }
    void ScriptSystem::HSetScale(void* c, NebulaEntity id, NebulaVec3 v) { if (Entity* e = Self(c)->Resolve(id)) e->transform.scale = FromApi(v); }

    int ScriptSystem::HHasBody(void* c, NebulaEntity id) { const Entity* e = Self(c)->Resolve(id); return e && e->rigidBody ? 1 : 0; }
    double ScriptSystem::HMass(void* c, NebulaEntity id) { const Entity* e = Self(c)->Resolve(id); return e && e->rigidBody ? e->rigidBody->mass : 0.0; }

    NebulaVec3 ScriptSystem::HGetVel(void* c, NebulaEntity id)
    {
        const Entity* e = Self(c)->Resolve(id);
        if (!e || !e->rigidBody) return { 0, 0, 0 };
        const double* v = e->rigidBody->velocity;
        return { static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]) };
    }

    void ScriptSystem::HSetVel(void* c, NebulaEntity id, NebulaVec3 v)
    {
        Entity* e = Self(c)->Resolve(id);
        if (!e || !e->rigidBody) return;
        e->rigidBody->velocity[0] = v.x; e->rigidBody->velocity[1] = v.y; e->rigidBody->velocity[2] = v.z;
    }

    void ScriptSystem::HForce(void* c, NebulaEntity id, NebulaVec3 f)
    {
        Entity* e = Self(c)->Resolve(id);
        if (!e || !e->rigidBody) return;
        // Kuvvetler toplanır (oyun mantığının yazdığı kuvvet + betikler); fizik bu karenin adımlarında sabit uygular.
        e->rigidBody->externalForce[0] += f.x; e->rigidBody->externalForce[1] += f.y; e->rigidBody->externalForce[2] += f.z;
    }

    void ScriptSystem::HImpulse(void* c, NebulaEntity id, NebulaVec3 j)
    {
        Entity* e = Self(c)->Resolve(id);
        if (!e || !e->rigidBody || e->rigidBody->mass <= 0.0 || e->rigidBody->kinematic) return;
        const double w = 1.0 / e->rigidBody->mass; // Δv = J / m
        e->rigidBody->velocity[0] += j.x * w; e->rigidBody->velocity[1] += j.y * w; e->rigidBody->velocity[2] += j.z * w;
    }

    void ScriptSystem::HAddBody(void* c, NebulaEntity id, double mass)
    {
        Entity* e = Self(c)->Resolve(id);
        if (!e || e->rigidBody) return;
        e->rigidBody = RigidBodyComponent{};
        e->rigidBody->mass = mass > 0.0 ? mass : 1.0;
        e->rigidBody->mutualGravity = false;
    }

    void ScriptSystem::HAddCollider(void* c, NebulaEntity id, int shape, float radius)
    {
        Entity* e = Self(c)->Resolve(id);
        if (!e) return;
        e->collider = ColliderComponent{};
        e->collider->shape = shape == 1 ? ColliderShape::Plane : ColliderShape::Sphere;
        e->collider->radius = radius;
    }

    void ScriptSystem::HColor(void* c, NebulaEntity id, float r, float g, float b)
    {
        Entity* e = Self(c)->Resolve(id);
        if (!e || !e->meshRenderer) return;
        e->meshRenderer->useColor = true;
        e->meshRenderer->color[0] = r; e->meshRenderer->color[1] = g; e->meshRenderer->color[2] = b;
        // "Gerçekçi (PBR)" görünümde yüzey rengi malzemenin temel rengidir.
        e->meshRenderer->material.baseColor[0] = r; e->meshRenderer->material.baseColor[1] = g; e->meshRenderer->material.baseColor[2] = b;
    }

    void ScriptSystem::HEmissive(void* c, NebulaEntity id, float r, float g, float b, float strength)
    {
        Entity* e = Self(c)->Resolve(id);
        if (!e || !e->meshRenderer) return;
        SurfaceMaterial& m = e->meshRenderer->material;
        m.emissive[0] = r; m.emissive[1] = g; m.emissive[2] = b;
        m.emissiveStrength = std::max(strength, 0.0f);
    }

    int ScriptSystem::HDeveloperMode(void* c) { return Self(c)->m_developerMode ? 1 : 0; }

    // ---- Sürüm 5: pilot yardımcısı ----
    void ScriptSystem::HSetPilotVehicle(void* c, NebulaEntity e) { if (Self(c)->m_pilot) Self(c)->m_pilot->vehicle = e; }
    NebulaEntity ScriptSystem::HGetTarget(void* c) { return Self(c)->m_pilot ? Self(c)->m_pilot->target : 0; }
    void ScriptSystem::HSetTarget(void* c, NebulaEntity e) { if (Self(c)->m_pilot) Self(c)->m_pilot->target = e; }
    int ScriptSystem::HGetAttitudeMode(void* c) { return Self(c)->m_pilot ? static_cast<int>(Self(c)->m_pilot->mode) : 0; }
    void ScriptSystem::HSetAttitudeMode(void* c, int mode)
    {
        if (Self(c)->m_pilot && mode >= 0 && mode < static_cast<int>(AttitudeMode::Count)) Self(c)->m_pilot->SetMode(static_cast<AttitudeMode>(mode));
    }
    void ScriptSystem::HAttitudeOverride(void* c) { if (Self(c)->m_pilot) Self(c)->m_pilot->ManualOverride(); }

    int ScriptSystem::HAttitudeControl(void* c, const NebulaAttitudeInput* in, double* u)
    {
        ScriptSystem* s = Self(c);
        if (!s->m_pilot || !in || !u || !s->m_scene || s->m_pilot->mode == AttitudeMode::Manual) return 0;
        AttitudeControlInput a;
        for (int k = 0; k < 9; ++k) a.bodyToWorld[k] = in->bodyToWorld[k];
        for (int k = 0; k < 3; ++k)
        {
            a.omega[k] = in->omega[k]; a.inertia[k] = in->inertia[k]; a.maxTorque[k] = in->maxTorque[k]; a.axis[k] = in->axis[k];
        }
        a.maxRate = in->maxRate > 0.0 ? in->maxRate : a.maxRate;
        return s->m_pilot->AttitudeCommand(*s->m_scene, s->m_physicsTime, a, u) ? 1 : 0;
    }

    int ScriptSystem::HTargetState(void* c, NebulaTargetState* out)
    {
        if (!out) return 0;
        *out = NebulaTargetState{};
        const PilotAssist* p = Self(c)->m_pilot;
        if (!p || !p->Relative().valid) return 0;
        const RelativeState& r = p->Relative();
        out->valid = 1;
        out->target = p->target;
        for (int k = 0; k < 3; ++k) { out->r[k] = r.r[k]; out->v[k] = r.v[k]; }
        out->distance = r.distance; out->speed = r.speed; out->closingSpeed = r.closingSpeed;
        out->closestTime = r.closestTime; out->closestDistance = r.closestDistance;
        return 1;
    }

    int ScriptSystem::HOrbitState(void* c, NebulaOrbitState* out)
    {
        if (!out) return 0;
        *out = NebulaOrbitState{};
        const PilotAssist* p = Self(c)->m_pilot;
        if (!p || !p->Orbit().valid) return 0;
        const OrbitSummary& o = p->Orbit();
        out->valid = 1;
        out->altitude = o.altitude; out->periapsisAltitude = o.periapsisAltitude; out->apoapsisAltitude = o.apoapsisAltitude;
        out->eccentricity = o.eccentricity; out->orbitalSpeed = o.orbitalSpeed; out->surfaceSpeed = o.surfaceSpeed;
        out->surfaceFrame = o.surfaceFrame ? 1 : 0;
        out->body = o.bodyEntity;
        out->inclinationDeg = o.inclinationDeg;
        return 1;
    }

    int ScriptSystem::HFlybyState(void* c, NebulaFlybyState* out)
    {
        if (!out) return 0;
        *out = NebulaFlybyState{};
        ScriptSystem* s = Self(c);
        if (!s->m_pilot || !s->m_scene) return 0;
        const TrajectoryForecast& f = s->m_forecaster.Update(*s->m_scene, s->m_scene->Find(s->m_pilot->vehicle), s->m_physicsTime);
        if (!f.valid) return 0;
        out->valid = 1;
        out->body = f.body;
        out->closestAltitude = f.closestDistance - f.bodyRadius;
        out->timeToClosest = f.closestTime - s->m_physicsTime;
        out->returns = f.returns ? 1 : 0;
        out->returnPeriapsisAltitude = f.returnPeriapsis - f.centerRadius;
        out->timeToReturn = f.endTime - s->m_physicsTime;
        return 1;
    }

    int ScriptSystem::HPlanState(void* c, NebulaPlanState* out)
    {
        if (!out) return 0;
        *out = NebulaPlanState{};
        const PilotAssist* p = Self(c)->m_pilot;
        if (!p || p->Plan().phase == PlanPhase::None) return 0;
        const TransferPlan& t = p->Plan();
        out->phase = static_cast<int>(t.phase);
        out->timeToArrival = t.arrivalTime - Self(c)->m_physicsTime;
        for (int k = 0; k < 3; ++k) out->dv[k] = t.dv[k];
        out->dvMagnitude = std::sqrt(t.dv[0] * t.dv[0] + t.dv[1] * t.dv[1] + t.dv[2] * t.dv[2]);
        out->arrivalDvMagnitude = std::sqrt(t.arrivalDv[0] * t.arrivalDv[0] + t.arrivalDv[1] * t.arrivalDv[1] + t.arrivalDv[2] * t.arrivalDv[2]);
        return 1;
    }

    int ScriptSystem::HMakePlan(void* c)
    {
        ScriptSystem* s = Self(c);
        return s->m_pilot && s->m_scene && s->m_pilot->MakePlan(*s->m_scene, s->m_physicsTime) ? 1 : 0;
    }
    void ScriptSystem::HClearPlan(void* c) { if (Self(c)->m_pilot) Self(c)->m_pilot->ClearPlan(); }
    void ScriptSystem::HSetVehicleLimits(void* c, double rcsAccel, double mainAccel, double deltaV, double maxRate)
    {
        if (PilotAssist* p = Self(c)->m_pilot)
        {
            p->limits.rcsAccel = rcsAccel; p->limits.mainAccel = mainAccel; p->limits.deltaV = deltaV; p->limits.maxRate = maxRate;
        }
    }
    void ScriptSystem::HSetManeuverAssist(void* c, int on)
    {
        PilotAssist* p = Self(c)->m_pilot;
        if (!p) return;
        p->assist = on != 0;
        if (!p->assist) p->ClearPlan();
    }
    int ScriptSystem::HGetManeuverAssist(void* c) { return Self(c)->m_pilot && Self(c)->m_pilot->assist ? 1 : 0; }
    void ScriptSystem::HPwpfModulate(void*, NebulaPwpfState* state, const double* u, double dt, int* out)
    {
        if (!state || !u || !out) return;
        const Pwpf::Settings settings;
        for (int k = 0; k < 3; ++k)
        {
            Pwpf::State s{ state->filter[k], state->output[k] };
            out[k] = Pwpf::Step(settings, s, u[k], dt);
            state->filter[k] = s.filter;
            state->output[k] = s.output;
        }
    }

    void ScriptSystem::HTunnelScore(void* c, NebulaTunnelScore* out)
    {
        *out = NebulaTunnelScore{};
        const PilotAssist* p = Self(c)->m_pilot;
        if (!p) return;
        const TunnelScore& s = p->Score();
        out->seconds = s.seconds; out->insideSeconds = s.insideSeconds; out->points = s.points;
        out->rmsRatio = s.insideSeconds > 0.0 ? std::sqrt(s.sumSquares / s.insideSeconds) : 0.0;
        out->offset = s.offset; out->inside = s.inside ? 1 : 0; out->tunnel = s.tunnel;
    }

    int ScriptSystem::HRendezvousStart(void* c)
    {
        ScriptSystem* s = Self(c);
        return s->m_pilot && s->m_pilot->StartRendezvous(s->m_physicsTime) ? 1 : 0;
    }
    void ScriptSystem::HRendezvousStop(void* c) { if (Self(c)->m_pilot) Self(c)->m_pilot->StopRendezvous(); }
    int ScriptSystem::HRendezvousState(void* c, NebulaRendezvousState* out)
    {
        if (!out) return 0;
        *out = NebulaRendezvousState{};
        const PilotAssist* p = Self(c)->m_pilot;
        if (!p || p->Rendezvous().phase == RendezvousPhase::Off) return 0;
        const RendezvousStatus& r = p->Rendezvous();
        out->phase = static_cast<int>(r.phase);
        for (int k = 0; k < 3; ++k)
        {
            out->velocityToGain[k] = r.velocityToGain[k];
            out->relative[k] = r.relative[k];
            out->relativeVelocity[k] = r.relativeVelocity[k];
            out->waypoint[k] = r.waypoint[k];
        }
        out->timeToWaypoint = r.timeToWaypoint;
        out->range = r.range;
        out->rangeRate = r.rangeRate;
        std::snprintf(out->message, sizeof(out->message), "%s", r.message.c_str());
        return 1;
    }

    NebulaDVec3 ScriptSystem::HGetPositionD(void* c, NebulaEntity id)
    {
        const Entity* e = Self(c)->Resolve(id);
        if (!e) return { 0.0, 0.0, 0.0 };
        return { e->transform.position.x, e->transform.position.y, e->transform.position.z };
    }
    void ScriptSystem::HSetPositionD(void* c, NebulaEntity id, NebulaDVec3 v)
    {
        if (Entity* e = Self(c)->Resolve(id)) e->transform.position = Geometry::DVec3{ v.x, v.y, v.z };
    }
    int ScriptSystem::HGetCameraFree(void* c) { return Self(c)->m_gameplay && Self(c)->m_gameplay->State().cameraFree ? 1 : 0; }
    void ScriptSystem::HSetCameraFree(void* c, int free) { if (Self(c)->m_gameplay) Self(c)->m_gameplay->SetCameraFree(free != 0); }
    void ScriptSystem::HSelectThrusters(void* c, NebulaEntity vehicle, NebulaVec3 t, NebulaVec3 r)
    {
        const Entity* e = Self(c)->Resolve(vehicle);
        if (!e || !Self(c)->m_scene) return;
        const double tr[3] = { t.x, t.y, t.z }, ro[3] = { r.x, r.y, r.z };
        Thrusters::Select(*Self(c)->m_scene, e->name, tr, ro);
    }
    void ScriptSystem::HSetThrusterGroup(void* c, NebulaEntity vehicle, int group, float level)
    {
        const Entity* e = Self(c)->Resolve(vehicle);
        if (e && Self(c)->m_scene) Thrusters::SetGroupLevel(*Self(c)->m_scene, e->name, group, level);
    }
    int ScriptSystem::HGetCockpitView(void* c) { return Self(c)->m_gameplay && Self(c)->m_gameplay->State().cockpitView ? 1 : 0; }
    void ScriptSystem::HSetCockpitView(void* c, int on) { if (Self(c)->m_gameplay) Self(c)->m_gameplay->SetCockpitView(on != 0); }

    void ScriptSystem::HCameraView(void* c, float distance, float yawDeg, float pitchDeg)
    {
        if (Self(c)->m_gameplay) Self(c)->m_gameplay->RequestCameraView(distance, yawDeg, pitchDeg);
    }

    void ScriptSystem::HMesh(void* c, NebulaEntity id, const char* mesh)
    {
        Entity* e = Self(c)->Resolve(id);
        if (!e || !mesh) return;
        if (!e->meshRenderer) e->meshRenderer = MeshRendererComponent{};
        e->meshRenderer->mesh = mesh;
    }

    int ScriptSystem::HKeyDown(void* c, int key) { const ScriptSystem* s = Self(c); return s->m_input && key >= 0 && key < 256 && s->m_input->down[key] ? 1 : 0; }
    int ScriptSystem::HKeyPressed(void* c, int key) { const ScriptSystem* s = Self(c); return s->m_input && key >= 0 && key < 256 && s->m_input->pressed[key] ? 1 : 0; }
    double ScriptSystem::HTime(void* c) { return Self(c)->m_time; }
    void ScriptSystem::HLog(void* c, const char* message) { Self(c)->AddLog(message ? message : "", false); }
    void ScriptSystem::HAddScore(void* c, int points) { if (Self(c)->m_gameplay) Self(c)->m_gameplay->AddScore(points); }
    int ScriptSystem::HScore(void* c) { return Self(c)->m_gameplay ? Self(c)->m_gameplay->State().score : 0; }

    // ---- Sürüm 2 ----
    void ScriptSystem::HSetMass(void* c, NebulaEntity id, double kg)
    {
        Entity* e = Self(c)->Resolve(id);
        if (e && e->rigidBody && kg > 0.0) e->rigidBody->mass = kg;
    }
    NebulaVec3 ScriptSystem::HGetGravity(void* c)
    {
        const Scene* s = Self(c)->m_scene;
        if (!s) return { 0, 0, 0 };
        const double* g = s->environment.gravity;
        return { static_cast<float>(g[0]), static_cast<float>(g[1]), static_cast<float>(g[2]) };
    }
    void ScriptSystem::HSetGravity(void* c, NebulaVec3 g)
    {
        if (Scene* s = Self(c)->m_scene) { s->environment.gravity[0] = g.x; s->environment.gravity[1] = g.y; s->environment.gravity[2] = g.z; }
    }
    float ScriptSystem::HRaycast(void* c, NebulaVec3 origin, NebulaVec3 dir, float maxDistance, NebulaEntity ignore, NebulaEntity* hit)
    {
        if (hit) *hit = 0;
        const Scene* s = Self(c)->m_scene;
        const double len = std::sqrt(double(dir.x) * dir.x + double(dir.y) * dir.y + double(dir.z) * dir.z);
        if (!s || len <= 0.0 || maxDistance <= 0.0f) return -1.0f;
        const double o[3] = { origin.x, origin.y, origin.z };
        const double d[3] = { dir.x / len, dir.y / len, dir.z / len };
        double t = 0.0;
        EntityId id = InvalidEntity;
        if (!RaycastColliders(*s, o, d, maxDistance, t, id, ignore)) return -1.0f;
        if (hit) *hit = id;
        return static_cast<float>(t);
    }
    float ScriptSystem::HPadAxis(void* c, int axis)
    {
        const ScriptInputState* in = Self(c)->m_input;
        return in && axis >= 0 && axis < 6 ? in->padAxes[axis] : 0.0f;
    }
    int ScriptSystem::HPadDown(void* c, int b) { const ScriptInputState* in = Self(c)->m_input; return in && b >= 0 && b < 16 && in->padDown[b] ? 1 : 0; }
    int ScriptSystem::HPadPressed(void* c, int b) { const ScriptInputState* in = Self(c)->m_input; return in && b >= 0 && b < 16 && in->padPressed[b] ? 1 : 0; }
    int ScriptSystem::HPadConnected(void* c) { const ScriptInputState* in = Self(c)->m_input; return in && in->padConnected ? 1 : 0; }

    ScriptHudItem& ScriptSystem::HudItem(const char* label)
    {
        const std::string key = label ? label : "";
        for (ScriptHudItem& h : m_hud)
            if (h.label == key) return h;
        m_hud.push_back({ key, {}, -1.0f });
        return m_hud.back();
    }
    void ScriptSystem::HHudText(void* c, const char* label, const char* value) { Self(c)->HudItem(label).text = value ? value : ""; }
    void ScriptSystem::HHudBar(void* c, const char* label, float f) { Self(c)->HudItem(label).bar = f < 0.0f ? -1.0f : std::min(f, 1.0f); }
    void ScriptSystem::HFinish(void* c, int success, const char* message)
    {
        if (Self(c)->m_gameplay) Self(c)->m_gameplay->FinishLevel(success != 0, message ? message : "");
    }
    void ScriptSystem::HCameraTarget(void* c, NebulaEntity id) { if (Self(c)->m_gameplay) Self(c)->m_gameplay->SetCameraTarget(id); }
    void ScriptSystem::HPlayNote(void* c, int instrument, int note, int velocity, float seconds)
    {
        if (IGameAudio* a = Self(c)->m_audio) a->PlayNote(instrument, note, velocity, seconds);
    }
    void ScriptSystem::HStartTone(void* c, int voice, int instrument, int note, int velocity)
    {
        if (IGameAudio* a = Self(c)->m_audio) a->StartTone(voice, instrument, note, velocity);
    }
    void ScriptSystem::HStopTone(void* c, int voice) { if (IGameAudio* a = Self(c)->m_audio) a->StopTone(voice); }
    void ScriptSystem::HPlaySound(void* c, const char* name) { if (IGameAudio* a = Self(c)->m_audio) a->PlayEffect(name ? name : ""); }
}

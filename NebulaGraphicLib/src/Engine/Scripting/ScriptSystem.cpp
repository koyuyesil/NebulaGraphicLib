#include "ScriptSystem.h"

#include "../Gameplay/GameplaySystem.h"

#include <algorithm>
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
        unsigned long GuardedCall(Scripting::Script* script, int what, float deltaSeconds)
        {
#if defined(_MSC_VER)
            __try
            {
                if (what == 0) script->OnCreate();
                else if (what == 1) script->OnUpdate(deltaSeconds);
                else script->OnDestroy();
                return 0;
            }
            __except (EXCEPTION_EXECUTE_HANDLER)
            {
                return GetExceptionCode();
            }
#else
            if (what == 0) script->OnCreate();
            else if (what == 1) script->OnUpdate(deltaSeconds);
            else script->OnDestroy();
            return 0;
#endif
        }

        const char* PhaseName(int what) { return what == 0 ? "OnCreate" : (what == 1 ? "OnUpdate" : "OnDestroy"); }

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

    bool ScriptSystem::Call(Instance& instance, int what, float deltaSeconds)
    {
        if (!instance.script || instance.faulted) return false;
        const unsigned long code = GuardedCall(instance.script, what, deltaSeconds);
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
        Scene* previous = m_scene;
        m_scene = scene;
        for (Instance& i : m_instances) DestroyInstance(i);
        m_instances.clear();
        m_pendingDestroy.clear();
        m_scene = previous;
    }

    void ScriptSystem::Update(Scene& scene, const ScriptInputState& input, double time, float deltaSeconds, GameplaySystem* gameplay)
    {
        m_scene = &scene;
        m_input = &input;
        m_time = time;
        m_gameplay = gameplay;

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
}

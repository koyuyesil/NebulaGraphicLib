#pragma once

// Betik çalışma sistemi: derlenmiş betik DLL'ini yükler, ScriptComponent'li nesneler için betik örnekleri oluşturur ve
// Oynat sırasında OnCreate / OnUpdate / OnDestroy çağırır. Motor işlevleri betiğe NebulaHost tablosuyla verilir
// (include/NebulaScript.h). Yeniden derlemede (sıcak yükleme) önce tüm örnekler yok edilir (OnDestroy), eski DLL
// boşaltılır, yenisi yüklenir; örnekler bir sonraki karede yeniden oluşturulur (betiğin iç durumu sıfırlanır).
// Betikteki çökme (erişim ihlali, işlenmemiş istisna) yakalanır: o betik durdurulur, düzenleyici çalışmaya devam eder.

#include "../Scene/Scene.h"
#include "NebulaScript.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Nebula
{
    class GameplaySystem;

    struct ScriptInputState
    {
        bool down[256] = {};
        bool pressed[256] = {};
    };

    struct ScriptLogEntry
    {
        double time = 0.0;
        std::string text;
        bool error = false;
    };

    class ScriptSystem
    {
    public:
        ScriptSystem();
        ~ScriptSystem();
        ScriptSystem(const ScriptSystem&) = delete;
        ScriptSystem& operator=(const ScriptSystem&) = delete;

        // DLL'i yükler (öncekini örnekleriyle birlikte kaldırır). Yol UTF-8.
        bool LoadModule(const std::string& dllPath, std::string* error);
        void UnloadModule();
        bool IsLoaded() const { return m_module != nullptr; }
        const std::string& ModulePath() const { return m_modulePath; }
        const std::vector<std::string>& Classes() const { return m_classes; }
        bool HasClass(const std::string& name) const;
        uint64_t Generation() const { return m_generation; }   // her yüklemede artar

        // Oynat sırasında her karede, fizikten önce. time: Oynat'tan beri geçen süre (s).
        void Update(Scene& scene, const ScriptInputState& input, double time, float deltaSeconds, GameplaySystem* gameplay);
        // Tüm örnekleri yok eder (Durdur, sahne değişimi). scene: OnDestroy'un erişeceği sahne (nullptr olabilir).
        void StopAll(Scene* scene);
        size_t InstanceCount() const { return m_instances.size(); }

        // Konsol
        const std::vector<ScriptLogEntry>& Log() const { return m_log; }
        void ClearLog() { m_log.clear(); }
        void AddLog(const std::string& text, bool error);
        static constexpr size_t MaxLogEntries = 2000;

    private:
        struct Instance
        {
            EntityId entity = InvalidEntity;
            std::string className;
            Scripting::Script* script = nullptr;
            bool created = false;
            bool faulted = false;
        };

        void DestroyInstance(Instance& instance);
        bool Call(Instance& instance, int what, float deltaSeconds);
        void ProcessPendingDestroys();
        void BuildHost();

        // NebulaHost işlevleri (context = ScriptSystem*)
        static NebulaEntity HFind(void*, const char*);
        static NebulaEntity HCreate(void*, const char*, const char*);
        static void HDestroy(void*, NebulaEntity);
        static int HValid(void*, NebulaEntity);
        static const char* HName(void*, NebulaEntity);
        static int HIsActive(void*, NebulaEntity);
        static void HSetActive(void*, NebulaEntity, int);
        static NebulaVec3 HGetPos(void*, NebulaEntity);
        static void HSetPos(void*, NebulaEntity, NebulaVec3);
        static NebulaVec3 HGetRot(void*, NebulaEntity);
        static void HSetRot(void*, NebulaEntity, NebulaVec3);
        static NebulaVec3 HGetScale(void*, NebulaEntity);
        static void HSetScale(void*, NebulaEntity, NebulaVec3);
        static int HHasBody(void*, NebulaEntity);
        static double HMass(void*, NebulaEntity);
        static NebulaVec3 HGetVel(void*, NebulaEntity);
        static void HSetVel(void*, NebulaEntity, NebulaVec3);
        static void HForce(void*, NebulaEntity, NebulaVec3);
        static void HImpulse(void*, NebulaEntity, NebulaVec3);
        static void HColor(void*, NebulaEntity, float, float, float);
        static void HMesh(void*, NebulaEntity, const char*);
        static void HAddBody(void*, NebulaEntity, double);
        static void HAddCollider(void*, NebulaEntity, int, float);
        static int HKeyDown(void*, int);
        static int HKeyPressed(void*, int);
        static double HTime(void*);
        static void HLog(void*, const char*);
        static void HAddScore(void*, int);
        static int HScore(void*);
        Entity* Resolve(NebulaEntity id) const;

        void* m_module = nullptr;                 // HMODULE
        std::string m_modulePath;
        std::vector<std::string> m_classes;
        uint64_t m_generation = 0;
        void* m_createFn = nullptr;
        void* m_destroyFn = nullptr;

        std::vector<Instance> m_instances;
        std::vector<EntityId> m_pendingDestroy;
        std::vector<std::string> m_warned;        // bulunamayan sınıf uyarısı bir kez yazılır

        NebulaHost m_host{};
        Scene* m_scene = nullptr;
        const ScriptInputState* m_input = nullptr;
        GameplaySystem* m_gameplay = nullptr;
        double m_time = 0.0;
        std::string m_nameBuffer;
        std::vector<ScriptLogEntry> m_log;
    };
}

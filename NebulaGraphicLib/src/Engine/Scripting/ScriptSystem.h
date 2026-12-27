#pragma once

// Betik çalışma sistemi: derlenmiş betik DLL'ini yükler, ScriptComponent'li nesneler için betik örnekleri oluşturur ve
// Oynat sırasında OnCreate / OnUpdate / OnDestroy çağırır. Motor işlevleri betiğe NebulaHost tablosuyla verilir
// (include/NebulaScript.h). Yeniden derlemede (sıcak yükleme) önce tüm örnekler yok edilir (OnDestroy), eski DLL
// boşaltılır, yenisi yüklenir; örnekler bir sonraki karede yeniden oluşturulur (betiğin iç durumu sıfırlanır).
// Betikteki çökme (erişim ihlali, işlenmemiş istisna) yakalanır: o betik durdurulur, düzenleyici çalışmaya devam eder.

#include "../Physics/TrajectoryForecast.h"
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
        // Gamepad (XInput ilk denetleyici); düzen NebulaScript.h Pad ile aynı.
        bool padConnected = false;
        float padAxes[6] = {};
        bool padDown[16] = {};
        bool padPressed[16] = {};
    };

    // Betiklerin HUD satırı (her karede yazılır).
    struct ScriptHudItem
    {
        std::string label;
        std::string text;
        float bar = -1.0f;   // [0, 1]; < 0: çubuk yok
    };

    class IGameAudio;
    struct ContactEvent;
    struct TriggerEvent;
    class PilotAssist;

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
        // Fizikten sonra: çarpışma ve tetik olaylarını ilgili nesnelerin betiklerine iletir (OnCollision, OnTriggerEnter),
        // ardından OnLateUpdate çağrılır.
        void PostPhysics(Scene& scene, const std::vector<ContactEvent>& contacts, const std::vector<TriggerEvent>& triggers,
            GameplaySystem* gameplay, float deltaSeconds);
        // Betiklerin ses çağrılarının gideceği arka uç (nullptr: sessiz).
        void SetAudio(IGameAudio* audio) { m_audio = audio; }
        // Geliştirici modu: betiklere isDeveloperMode ile bildirilir (sonsuz yakıt gibi kolaylıklar betiğe bağlıdır).
        void SetDeveloperMode(bool on) { m_developerMode = on; }
        // Pilot yardımcısı (API v5) ve fizik saati (plan ve yönelim hesapları için). nullptr: işlevler etkisiz.
        void SetPilotAssist(PilotAssist* pilot, double physicsTime) { m_pilot = pilot; m_physicsTime = physicsTime; }
        bool DeveloperMode() const { return m_developerMode; }
        const std::vector<ScriptHudItem>& Hud() const { return m_hud; }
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
        bool Call(Instance& instance, int what, float deltaSeconds, NebulaEntity other = 0, float speed = 0.0f);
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
        static void HSetMass(void*, NebulaEntity, double);
        static NebulaVec3 HGetGravity(void*);
        static void HSetGravity(void*, NebulaVec3);
        static float HRaycast(void*, NebulaVec3, NebulaVec3, float, NebulaEntity, NebulaEntity*);
        static float HPadAxis(void*, int);
        static int HPadDown(void*, int);
        static int HPadPressed(void*, int);
        static int HPadConnected(void*);
        static void HHudText(void*, const char*, const char*);
        static void HHudBar(void*, const char*, float);
        static void HFinish(void*, int, const char*);
        static void HCameraTarget(void*, NebulaEntity);
        static void HPlayNote(void*, int, int, int, float);
        static void HStartTone(void*, int, int, int, int);
        static void HStopTone(void*, int);
        static void HPlaySound(void*, const char*);
        static void HEmissive(void*, NebulaEntity, float, float, float, float);
        static void HCameraView(void*, float, float, float);
        static int HGetCameraFree(void*);
        static int HDeveloperMode(void*);
        static void HSetCameraFree(void*, int);
        static void HSetPilotVehicle(void*, NebulaEntity);
        static NebulaEntity HGetTarget(void*);
        static void HSetTarget(void*, NebulaEntity);
        static int HGetAttitudeMode(void*);
        static void HSetAttitudeMode(void*, int);
        static void HAttitudeOverride(void*);
        static int HAttitudeControl(void*, const NebulaAttitudeInput*, double*);
        static int HTargetState(void*, NebulaTargetState*);
        static int HOrbitState(void*, NebulaOrbitState*);
        static int HFlybyState(void*, NebulaFlybyState*);
        static int HPlanState(void*, NebulaPlanState*);
        static int HMakePlan(void*);
        static void HClearPlan(void*);
        static NebulaDVec3 HGetPositionD(void*, NebulaEntity);
        static void HSetPositionD(void*, NebulaEntity, NebulaDVec3);
        static int HRendezvousStart(void*);
        static void HRendezvousStop(void*);
        static int HRendezvousState(void*, NebulaRendezvousState*);
        static int HGetCockpitView(void*);
        static void HSetCockpitView(void*, int);
        static void HSelectThrusters(void*, NebulaEntity, NebulaVec3, NebulaVec3);
        static void HSetThrusterGroup(void*, NebulaEntity, int, float);
        static void HSetVehicleLimits(void*, double, double, double, double);
        static void HSetManeuverAssist(void*, int);
        static int HGetManeuverAssist(void*);
        static void HTunnelScore(void*, NebulaTunnelScore*);
        static void HPwpfModulate(void*, NebulaPwpfState*, const double*, double, int*);
        ScriptHudItem& HudItem(const char* label);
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
        std::vector<ScriptHudItem> m_hud;
        IGameAudio* m_audio = nullptr;
        bool m_developerMode = false;
        PilotAssist* m_pilot = nullptr;
        double m_physicsTime = 0.0;
        TrajectoryForecaster m_forecaster;        // yakın geçiş öngörüsü (yalnız betik isteyince hesaplanır)
    };
}

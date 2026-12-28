#pragma once

// Oynatılan sahnenin kare güncellemesi: düzenleyicinin Oynat modu ve dışa aktarılan oyun aynı sırayı kullanır.
//
// Sıra (Gregory, Game Engine Architecture 3. bs. §16.6): girdi → oyun mantığı (kuvvetler) → betikler →
// fizik adımları (sabit adım, birikimli zaman) → tetikler ve kurallar → olaylar (OnCollision, OnTriggerEnter).
// Animasyon (döndürücüler) ve izler de burada ilerler; düzenleme hali değişmez.

#include "../../Engine/Audio/GameAudio.h"
#include "../../Engine/Combat/CombatAutonomy.h"
#include "../../Engine/Combat/CombatSystem.h"
#include "../Combat/CombatFeedback.h"
#include "../Combat/EncounterDirector.h"
#include "../../Engine/Gameplay/GameplaySystem.h"
#include "../../Engine/Physics/RouteMonitor.h"
#include "../../Engine/Physics/PhysicsWorld.h"
#include "../../Engine/Physics/TimeWarp.h"
#include "../../Engine/Vehicle/PilotAssist.h"
#include "../../Engine/Control/ControlChannel.h"
#include "../Input/VehicleInputMap.h"
#include "../../Engine/Scene/PhysicsMaterialSystem.h"
#include "../../Engine/Scene/Scene.h"
#include "../../Engine/Scripting/ScriptSystem.h"
#include "../Camera/OrbitCamera.h"

#include <unordered_map>

namespace NebulaApp
{
    struct FrameInput
    {
        Nebula::GameInput game;              // oyuncu kontrolü (hareket, zıplama)
        Nebula::ScriptInputState keys;       // betiklerin gördüğü klavye (sanal tuş kodları) ve gamepad
    };

    class SceneRuntime
    {
    public:
        // Oynatma başlangıcı: fizik, oyun durumu ve betik saati sıfırlanır.
        void Reset();
        // Kesintisiz bölüm devri: oyuncunun kadrajı (uzaklık, bakış yönü) sonraki karede yeniden kurulmaz.
        void KeepCamera() { m_keepCamera = true; }

        // Bir kare. scripts boş olabilir (betiksiz oyun).
        void Update(Nebula::Scene& scene, const FrameInput& input, float dt, Nebula::ScriptSystem* scripts);

        // Fiziksel malzemeden türetilen özellikler (m = ρV, μ, e): ölçek veya malzeme değişince güncellenir.
        static void UpdateDerivedProperties(Nebula::Scene& scene, const Nebula::MeshVolumeQuery& meshVolume);

        // Kamera takibi: betiğin seçtiği hedef, yoksa oyuncu; hedefe üstel yaklaşma (zaman sabiti 1/8 s, kare hızından bağımsız).
        static void FollowCamera(const Nebula::Scene& scene, OrbitCamera& camera, float dt, Nebula::GameplaySystem* gameplay = nullptr,
            bool allowChase = true);   // allowChase: gövdeye bağlı takip (harita ve sabit çekim kamerasında kapalı)

        // Oyun olaylarının sesleri (toplama, görev sonu). nullptr: sessiz.
        Nebula::IGameAudio* audio = nullptr;

        Nebula::PhysicsWorld physics;
        Nebula::TimeWarp timeWarp;           // ',' yavaşlatır, '.' hızlandırır (klavye düzenindeki karakterle)
        Nebula::PilotAssist pilot;           // hedef (Tab), otomatik yönelim (T, 1–0), transfer planı (P)
        // Motorun sürdüğü araç (VehicleComponent): komut kapısı ve insan girdi eşlemesi. Betikle sürülen araçları etkilemez.
        Nebula::ControlChannel control;
        VehicleInputMap humanInput;
        Nebula::EntityId chaseVehicle = Nebula::InvalidEntity;   // takip kamerası kurulmuş motor aracı
        bool m_keepCamera = false;                                // KeepCamera: ilk karede kadraj kurulmaz
        uint32_t m_chaseConfiguration = 0;                        // kadrajın kurulduğu araç yapılandırması (VehicleComponent::configuration)
        // Otonom tırmanma (Engine/Vehicle/AscentGuidance): pilotlu araç "ascent" programı taşıyorsa sahne başında açılır;
        // komutları Autonomy kaynağından ControlChannel'a girer (insan girdisi eksen eksen önceliklidir). Bitince denetim insana.
        Nebula::AscentGuidance ascent;
        // Otonom apsis manevraları (Engine/Vehicle/ApsisManeuver): "apsisprogram" taşıyan pilotlu araçta sahne başında açılır.
        Nebula::ApsisManeuver maneuver;
        // Giriş koridoru hedeflemesi (Engine/Vehicle/EntryTargeting): "entryprogram" taşıyan pilotlu araçta sahne başında açılır.
        Nebula::EntryTargeting entry;
        // Rota izleme (Engine/Physics/RouteMonitor) ve kurtarma planı (Engine/Orbital/RescuePlanner): VehicleCommand::rescue isteğiyle
        // seçenekler hesaplanır, uygulanabilir olan otonom yanma olarak kurulur (maneuver).
        Nebula::RouteMonitor route;
        std::vector<Nebula::Orbital::RescueOption> rescueOptions;
        double rescueTime = -1.0;            // fizik saati (s): seçeneklerin hesaplandığı an; −1 hesaplanmadı
        Nebula::ForecastImpulse PlannedImpulse() const;   // güdümün yapılmamış itkisi (rota öngörüsü için)
        void Rescue(const Nebula::Scene& scene, const Nebula::Entity& vehicle, int request, double t);
        // Bölüm devri: süren kurtarma yanması yeni bölümde de sürer (Reset'ten önce kopyala, sonra geri ver).
        bool RescueActive() const { return m_rescue && maneuver.Active(); }
        void ResumeRescue(const Nebula::ApsisManeuver& running, bool abandonFlyby);
        bool FlybyAbandoned() const { return m_flybyAbandoned; }
        Nebula::GameplaySystem gameplay;
        // Savaş (Engine/Combat): sahnede CombatComponent varsa açılır. Düşman araçları CombatAI ile (Autonomy kaynağı, araç başına
        // VehicleCommand), dalgalar SceneEnvironment::encounter dosyasından (EncounterDirector).
        Nebula::CombatSystem combat;
        EncounterDirector encounter;
        CombatFeedback feedback;             // ses, sarsıntı, parlama (Runtime/Combat/CombatFeedback)
        // Kabinde baş (Update'ten önce, kameradan): yürüme yönü başın sapmasına göredir; kaptan koltuğu dışında Q / E ve sağ çubuk
        // başı çevirir. Görünüm hareketidir, araca komut değildir.
        void CabinLook(const Nebula::Scene& scene, OrbitCamera& camera, const Nebula::ScriptInputState& keys, float dt);
        float headYawDeg = 0.0f;             // başın kabin çerçevesindeki sapması (uygulama kameradan yazar): yürüme yönü buna göre
        float headPitchDeg = 0.0f;           // başın yunuslaması (pilotun görünür başı için)
        bool flightAssist = true;            // uçuş yardımı (enerji sistemi olan savaş aracında; H)
        // Arayüzden (tıklanabilir yuvalar) gelen ayrık istekler: bir sonraki karede insan komutuna katılır.
        Nebula::VehicleCommand uiCommand;
        std::unordered_map<Nebula::EntityId, Nebula::CombatAiState> combatAi;
        double clock = 0.0;                  // betiklerin gördüğü oyun süresi

    private:
        int m_lastCollected = 0;
        bool m_insideHead = true;            // kamera pilotun miğferinin içinde (son karenin kamerasından)
        bool m_ascentStarted = false;
        bool m_maneuverStarted = false;
        bool m_entryStarted = false;
        bool m_rescue = false;               // süren manevra kurtarma isteğinden
        bool m_flybyAbandoned = false;
        bool m_lastEnded = false;
        bool m_encounterTried = false;
        bool m_aimAssistWasOn = false;
        float m_aimPause = 0.0f;        // s: elle dönüş bırakıldıktan sonra nişan yardımının beklemesi
        bool m_aimYield = false;        // pilot bu hedefteyken elle döndü: yardım yalnız burun hedefe yakınken
        Nebula::EntityId m_aimTarget = Nebula::InvalidEntity;
        void ApplyFlightAssist(const Nebula::Scene& scene, const Nebula::Entity& vehicle, Nebula::VehicleCommand& command) const;
        void UpdateCombatVehicles(Nebula::Scene& scene, double t);

        // Güdüm çevrimi: uçuş bilgisayarı gibi sabit aralıkla, fizik saatinin ızgarasında çalışır (PhysicsWorld::preStep); kat ayırma,
        // yanma başlangıcı ve yön komutları kare hızından bağımsızdır. Komutun sürekli kısmı çevrimler arasında tutulur.
        static constexpr double GuidancePeriod = 1.0 / 30.0;   // s (fizik adımının tam katına yuvarlanır)
        bool GuidanceActive() const { return ascent.Active() || maneuver.Active() || entry.Active(); }
        void StartGuidance(const Nebula::VehicleComponent& vehicle, double t);
        void SubmitGuidance(const Nebula::Scene& scene, const Nebula::Entity& vehicle, double t);
        void SubmitHeldGuidance(double t);
        void GuidanceStep(Nebula::Scene& scene, double t, double h);
        Nebula::VehicleCommand m_heldGuidance, m_heldHuman;
        double m_heldBurnEnd = -1.0;         // fizik saati (s): tutulan komutun kesme anı; −1 yok
    };
}

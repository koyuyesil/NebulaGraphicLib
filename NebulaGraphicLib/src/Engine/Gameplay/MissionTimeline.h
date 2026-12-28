#pragma once

// Görev zaman çizelgesi: kalkıştan geçen süreye (MET, T+) göre planlanmış aşamalar ve benzetimde gerçekleşip
// gerçekleşmedikleri. Plan içerikten gelir (görev paketi "timeline"); gerçekleşme fizikten algılanır (algılayıcı dizgesi):
//   ""                     yalnız zaman: T+ planlanan ana gelince geçilmiş sayılır
//   "liftoff:<araç>"       aracın havaya göre hızı 2 m/s'yi geçti
//   "maxq:<araç>"          dinamik basınç tepesi (q, tepeden %3 düşünce; an: tepenin anı)
//   "separation:<varlık>"  adı verilen kat ayrıldı (serbest kat listesinde)
//   "cutoff:<araç>"        motor kesildi (gaz > 0,5 iken 0'a indi; T+60 s sonrası)
//   "ignition"             otonom yanma ateşlendi (plana en çok IgnitionWindow uzak olan; AutonomyTimeline bildirir)
//   "deploystart:<varlık>" menteşeli eklentinin açılması başladı
//   "deploy:<varlık>"      menteşeli eklenti tam açıldı
// Durum: gerçekleşme planın ± tolerans (max(5 s, %3 T+), en çok 120 s) içindeyse Başarılı, dışındaysa Sapmalı; plan +
// tolerans geçtiği hâlde algılanmadıysa Kaçırıldı. Algılayıcısız olaylar zamanında Başarılı sayılır.
// Otonom görevler (task dolu; AutonomyTimeline) çalışma zamanında eklenir: zamanları güdümden gelir, kaçırılmış sayılmaz.

#include "../Scene/Scene.h"

#include <string>
#include <vector>

namespace Nebula
{
    struct TimelineEvent
    {
        enum class Status { Pending, Done, Off, Missed };
        std::string label;
        double plannedMet = 0.0;     // s (T+)
        std::string detect;          // algılayıcı; boş: yalnız zaman
        std::string task;            // otonom görevin anahtarı; boş: görev paketinin aşaması
        Status status = Status::Pending;
        double actualMet = -1.0;
        // Algılayıcı iç durumu
        double peak = 0.0, peakMet = 0.0;
        bool armed = false;
    };

    class MissionTimeline
    {
    public:
        void SetEvents(std::vector<TimelineEvent> events);
        void SetLaunchJd(double jd) { m_launchJd = jd; }
        double LaunchJd() const { return m_launchJd; }
        bool Valid() const { return m_launchJd > 0.0 && !m_events.empty(); }
        // Sahne saatinden MET: (epochJd − kalkış) · 86400 + t.
        double Met(const Scene& scene, double sceneTime) const;
        // Her fizik adımından sonra (ya da karede) çağrılır.
        void Update(const Scene& scene, double sceneTime);
        // Bölümden bölüme sürerken önceki MET'teki olaylar korunur; yeni sahne açılınca (MET geriye giderse) baştan.
        void Reset();
        const std::vector<TimelineEvent>& Events() const { return m_events; }
        // Otonom görevler: planla (yoksa ekler, bekliyorsa zamanını günceller), tamamla, bekleyenleri sil (anahtar öneki).
        void PlanTask(const std::string& key, const std::string& label, double met);
        void CompleteTask(const std::string& key, double met);
        void DropPendingTasks(const std::string& prefix);
        // "ignition" aşamaları: plan anı met'e IgnitionWindow'dan yakın olan ilk bekleyen aşama.
        static constexpr double IgnitionWindow = 900.0;   // s
        bool IgnitionPlanned(double met) const;
        void Ignition(double met);
        double LastMet() const { return m_lastMet; }
        static double Tolerance(double plannedMet);

    private:
        void Sort();
        std::vector<TimelineEvent> m_events;
        double m_launchJd = 0.0;
        double m_lastMet = -1e30;
    };
}

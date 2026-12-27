#pragma once

// Zamanlı motor kesme: güdüm her karede kesmeye kalan süreyi (t_go) hesaplayıp VehicleCommand::burnTime ile verir; motor fizik
// adımının içinde kesilir (VehicleController). Böylece kesme anı ve Δv kare hızından bağımsızdır. Apollo/Saturn IGM ve Shuttle
// PEG'deki gibi t_go tabanlı kesme: t_go = (hedef − değer) / (itkinin verdiği değişim hızı). Doğrusallaştırma hatası süreyle
// azalır; son karede bir karelik süreye uygulanır.

#include "../Control/VehicleControl.h"

namespace Nebula
{
    namespace BurnCutoff
    {
        constexpr double Tolerance = 2e-4;   // s: bundan kısa kalan yanma tamamlanmış sayılır (20 m/s²'de 4 mm/s)

        // İtkinin ivmesi eylemsiz eksende (gövde +Y yönü × büyüklük, m/s²).
        inline void Acceleration(const VehicleObservation& o, double magnitude, double out[3])
        {
            const double nose[3] = { o.bodyToWorld[1], o.bodyToWorld[4], o.bodyToWorld[7] };
            for (int k = 0; k < 3; ++k)
                out[k] = magnitude * (o.sceneFromInertial[k] * nose[0] + o.sceneFromInertial[3 + k] * nose[1] + o.sceneFromInertial[6 + k] * nose[2]);
        }

        // Kalan süre (s); itki hedefe yaklaştırmıyorsa −1 (sınır yok).
        inline double TimeToGo(double value, double target, double rate)
        {
            const double t = rate != 0.0 ? (target - value) / rate : -1.0;
            return t >= 0.0 && t < 1e6 ? t : -1.0;
        }
        inline bool Complete(double timeToGo) { return timeToGo >= 0.0 && timeToGo < Tolerance; }
    }
}

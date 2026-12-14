#pragma once

// İtici alevleri (ThrusterComponent): araca bağlı alev mesh'lerinin konumu, yönü ve boyu; RCS itici seçimi.
//
//  - Seçici (Select): öteleme t ve dönme r komutları (gövde ekseninde, −1…1) için her RCS iticisinin düzeyi
//    clamp(f̂·t + τ̂·r, 0, 1); f̂ = −d itki yönü, τ̂ = (m × f̂)/|m × f̂| tork yönü (m ağız konumu). Komutla aynı yönde
//    kuvvet ya da tork veren iticiler yanar. İşaret tabanlı itici seçimi (jet select) mantığıdır; yalnız görsel düzeydir,
//    aracın itkisi ve torku dinamik modelinden gelir (Wie, "Space Vehicle Dynamics and Control", 2. bs., §7.1 ve §7.5:
//    itici yerleşimi ve tork üretimi; Kaplan, "Modern Spacecraft Dynamics and Control", 1976, §5.1).
//  - Yerleşim (Update): alev, gövde dönmesi M ile ağıza taşınır; koninin +Y ekseni egzoz yönüne döner. Boy:
//    minLength + (length − minLength)·düzey·titreşim; titreşim zamana ve itici sırasına bağlı (belirlenimci).

#include "../Scene/Scene.h"

#include <string>

namespace Nebula
{
    namespace Thrusters
    {
        // Araç adına bağlı RCS (grup 0) iticilerinin düzeylerini komuttan seçer.
        void Select(Scene& scene, const std::string& vehicle, const double translate[3], const double rotate[3]);
        // Bir gruptaki bütün iticilerin düzeyi (ör. grup 1 ana motor = gaz kolu).
        void SetGroupLevel(Scene& scene, const std::string& vehicle, int group, float level);
        // Tek iticinin düzeyi (seçicinin yerine; testler ve özel denetim için).
        float Level(const ThrusterComponent& thruster, const double translate[3], const double rotate[3]);
        // Alevleri araçlarına göre yerleştirir ve boylandırır (fizikten ve betiklerden sonra, çizimden önce).
        void Update(Scene& scene, double time);
    }
}

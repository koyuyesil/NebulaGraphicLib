#pragma once

// İtici alevleri (ThrusterComponent): araca bağlı alev mesh'lerinin konumu, yönü ve boyu; RCS itici seçimi.
//
//  - Dağıtım (Allocate): itici i, kütle merkezine göre mᵢ = mount − pivot noktasında egzozun tersine (−dᵢ) itki verir;
//    düzeyler çekirdekteki eyleyici kümesiyle (Physics/Actuators: kapasiteye göre ölçeklenmiş NNLS, Bodson 2002) seçilir.
//    Araç dinamiği (VehicleDynamics) RCS'ini aynı kümeden türetir: alevler, uygulanan kuvvet ve torkla aynı iticilerdir.
//  - Yerleşim (Update): alev, gövde dönmesi M ile ağıza taşınır; koninin +Y ekseni egzoz yönüne döner. Boy:
//    minLength + (length − minLength)·düzey·titreşim; titreşim zamana ve itici sırasına bağlı (belirlenimci).

#include "../Physics/Actuators.h"
#include "../Scene/Scene.h"

#include <string>
#include <vector>

namespace Nebula
{
    namespace Thrusters
    {
        // Araç adına bağlı RCS (grup 0) iticilerinin düzeylerini komuttan seçer.
        void Select(Scene& scene, const std::string& vehicle, const double translate[3], const double rotate[3]);
        // Ayrılan katın ayırma motorlarının alevleri: itici varlığı katın adına bağlı, bu grupta; kat serbest uçuşta ve
        // ayırma motoru yanarken (FreeStageState::burnLeft > 0) tam düzey (VehicleController::EndFrame).
        constexpr int SeparationMotorGroup = 4;
        // Bir gruptaki bütün iticilerin düzeyi (ör. grup 1 ana motor = gaz kolu).
        void SetGroupLevel(Scene& scene, const std::string& vehicle, int group, float level);
        // İtici bileşeninden eyleyici (konum kütle merkezine göre; itki thrust, 0 ise defaultForce).
        Actuators::Actuator ToActuator(const ThrusterComponent& t, double defaultForce);
        // Verilen iticiler için düzeyler (levels[i] ∈ [0, 1]); Select bunu araca bağlı RCS iticileriyle çağırır.
        void Allocate(const std::vector<const ThrusterComponent*>& thrusters, const double translate[3], const double rotate[3],
            std::vector<float>& levels);
        // Alevleri araçlarına göre yerleştirir ve boylandırır (fizikten ve betiklerden sonra, çizimden önce).
        void Update(Scene& scene, double time);
        // Yerleşim önizlemesi (görsel test, yakalama "thrusterPreview"): verilen gruptaki bütün iticiler tam düzeyde
        // çizilir (−1: kapalı). Fiziği etkilemez.
        void SetPreviewGroup(int group);
    }
}

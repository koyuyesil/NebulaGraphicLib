#pragma once

// İtici alevleri (ThrusterComponent): araca bağlı alev mesh'lerinin konumu, yönü ve boyu; RCS itici seçimi.
//
//  - Dağıtım (Allocate, denetim dağıtımı / control allocation): her itici i, birim düzeyde gövdede f̂ᵢ = −dᵢ kuvveti
//    ve mᵢ × f̂ᵢ torku verir (mᵢ: ağzın kütle merkezine göre konumu, mount − pivot). Etki matrisi B = [f̂ᵢ ; (mᵢ × f̂ᵢ)/L] (L ortalama moment kolu; kuvvet ve tork aynı ölçekte),
//    istenen w = [t ; r] (öteleme ve dönme komutu, gövde ekseni, −1…1). Düzeyler x ≥ 0,
//    min ‖Bx − w‖² + λ‖x‖² (Tikhonov, λ küçük: eşdeğer çözümler arasında en az itkiyi ve simetriyi seçer); dışbükey
//    karesel programın kesin çözümü etkin küme yöntemiyle (Lawson & Hanson 1974, NNLS; Bodson 2002, "Evaluation of
//    optimization methods for control allocation", JGCD 25(4)). En büyük düzey
//    komutun büyüklüğüne ölçeklenir. Yalnız görseldir: aracın itkisi ve torku dinamik modelinden gelir.
//  - Yerleşim (Update): alev, gövde dönmesi M ile ağıza taşınır; koninin +Y ekseni egzoz yönüne döner. Boy:
//    minLength + (length − minLength)·düzey·titreşim; titreşim zamana ve itici sırasına bağlı (belirlenimci).

#include "../Scene/Scene.h"

#include <string>
#include <vector>

namespace Nebula
{
    namespace Thrusters
    {
        // Araç adına bağlı RCS (grup 0) iticilerinin düzeylerini komuttan seçer.
        void Select(Scene& scene, const std::string& vehicle, const double translate[3], const double rotate[3]);
        // Bir gruptaki bütün iticilerin düzeyi (ör. grup 1 ana motor = gaz kolu).
        void SetGroupLevel(Scene& scene, const std::string& vehicle, int group, float level);
        // Verilen iticiler için düzeyler (levels[i] ∈ [0, 1]); Select bunu araca bağlı RCS iticileriyle çağırır.
        void Allocate(const std::vector<const ThrusterComponent*>& thrusters, const double translate[3], const double rotate[3],
            std::vector<float>& levels);
        // Alevleri araçlarına göre yerleştirir ve boylandırır (fizikten ve betiklerden sonra, çizimden önce).
        void Update(Scene& scene, double time);
    }
}

#pragma once

// ControlChannel: bir aracın tek komut kapısı (Aşama 5). Her kaynak (insan, betik, otonomi, dış yapay zekâ) bu adımın
// komutunu Submit ile verir; Resolve etkin komutu birleştirir.
//
// Birleştirme kuralı (insan her an devralır):
//   1. Etkin denetleyici (SetController) sürekli girdilerin tabanını verir. Varsayılan: insan.
//   2. İnsan girdisi eksen başına önceliklidir: insanın ölü bölgeyi aşan dönme ya da öteleme ekseni ve sıfırdan büyük
//      gazı, denetleyicinin o eksenini ezer (Ay modülü betiğindeki "elle girdi o eksende öncelikli" kuralı).
//   3. Ayrık istekler (kip, hedef, plan, kat ayırma, zaman hızlandırma) bütün kaynaklardan birleştirilir; aynı alanda
//      çakışırsa insanınki geçerlidir.
//   4. Resolve sonrası gönderilen komutlar silinir: verilmeyen kaynak o adımda "girdi yok" sayılır.
// Kayıt (Record): birleşmiş komutlar sırasıyla saklanır; aynı görevin insan, betik ve TCP yollarından aynı komut dizisini
// ürettiği testte karşılaştırılır.

#include "VehicleControl.h"

#include <vector>

namespace Nebula
{
    class ControlChannel
    {
    public:
        void Reset();
        void SetController(ControlSource source) { m_controller = source; }
        ControlSource Controller() const { return m_controller; }

        void Submit(ControlSource source, const VehicleCommand& command);
        bool Submitted(ControlSource source) const { return m_has[static_cast<int>(source)]; }
        // Etkin komut; overridden[i]: 0 gaz, 1–3 öteleme, 4–6 dönme ekseninde insan denetleyiciyi ezdi.
        VehicleCommand Resolve(bool* humanOverride = nullptr);

        bool recording = false;
        const std::vector<VehicleCommand>& Record() const { return m_record; }

    private:
        static constexpr int SourceCount = static_cast<int>(ControlSource::Count);
        VehicleCommand m_commands[SourceCount];
        bool m_has[SourceCount] = {};
        ControlSource m_controller = ControlSource::Human;
        std::vector<VehicleCommand> m_record;
    };
}

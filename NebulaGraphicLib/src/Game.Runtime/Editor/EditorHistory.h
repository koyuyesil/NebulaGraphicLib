#pragma once

// Düzenleyici geçmişi (geri al / yinele) ve kaydedilmemiş değişiklik takibi.
// Yöntem: anlık görüntü (memento) tabanlı geçmiş (Gamma ve ark., "Design Patterns", 1994, Memento). Sahnenin tamamı
// SceneSerializer metnine çevrilir; düzenleme durulduğunda (fare/klavye bırakılmış, gizmo boşta) metin önceki
// durumdan farklıysa yeni bir geçmiş adımı kaydedilir. Böylece Özellikler penceresi, gizmo, menüler ve kısayollar
// ayrı ayrı komut nesnesi yazmadan geri alınabilir; yeni bir bileşen eklemek geçmişe ek iş getirmez.
// Metin %.17g ile yazıldığı için geri alma sayısal olarak birebirdir; nesne kimlikleri korunur (seçim kaybolmaz).

#include "../../Engine/Scene/Scene.h"

#include <string>
#include <vector>

namespace NebulaApp
{
    class EditorHistory
    {
    public:
        // Yeni başlangıç: yığınlar boşalır; sahne "kaydedilmiş" sayılır (saved = true) veya sayılmaz.
        void Reset(const Nebula::Scene& scene, bool saved);
        // Düzenleme durulduğunda her karede çağrılır. Sahne değiştiyse geçmişe yeni adım ekler (true döner).
        bool Capture(const Nebula::Scene& scene);

        bool CanUndo() const { return !m_undo.empty(); }
        bool CanRedo() const { return !m_redo.empty(); }
        bool Undo(Nebula::Scene& scene);
        bool Redo(Nebula::Scene& scene);

        // Kaydedilmemiş değişiklik var mı (son kayıt/açılıştan beri).
        bool IsDirty() const { return m_current != m_saved; }
        void MarkSaved() { m_saved = m_current; }
        size_t UndoCount() const { return m_undo.size(); }
        size_t RedoCount() const { return m_redo.size(); }

        static constexpr size_t MaxSteps = 256;

    private:
        bool Apply(Nebula::Scene& scene, const std::string& text);

        std::string m_current;
        std::string m_saved;
        std::vector<std::string> m_undo;
        std::vector<std::string> m_redo;
    };
}

#include "EditorHistory.h"

#include "../../Engine/Scene/SceneSerializer.h"

namespace NebulaApp
{
    void EditorHistory::Reset(const Nebula::Scene& scene, bool saved)
    {
        m_undo.clear();
        m_redo.clear();
        m_current = Nebula::SceneSerializer::ToText(scene);
        m_saved = saved ? m_current : std::string();
    }

    bool EditorHistory::Capture(const Nebula::Scene& scene)
    {
        std::string text = Nebula::SceneSerializer::ToText(scene);
        if (text == m_current) return false;
        m_undo.push_back(std::move(m_current));
        if (m_undo.size() > MaxSteps) m_undo.erase(m_undo.begin());
        m_redo.clear();
        m_current = std::move(text);
        return true;
    }

    bool EditorHistory::Apply(Nebula::Scene& scene, const std::string& text)
    {
        return Nebula::SceneSerializer::FromText(scene, text, nullptr);
    }

    bool EditorHistory::Undo(Nebula::Scene& scene)
    {
        if (m_undo.empty()) return false;
        std::string previous = std::move(m_undo.back());
        m_undo.pop_back();
        if (!Apply(scene, previous)) return false;
        m_redo.push_back(std::move(m_current));
        m_current = std::move(previous);
        return true;
    }

    bool EditorHistory::Redo(Nebula::Scene& scene)
    {
        if (m_redo.empty()) return false;
        std::string next = std::move(m_redo.back());
        m_redo.pop_back();
        if (!Apply(scene, next)) return false;
        m_undo.push_back(std::move(m_current));
        m_current = std::move(next);
        return true;
    }
}

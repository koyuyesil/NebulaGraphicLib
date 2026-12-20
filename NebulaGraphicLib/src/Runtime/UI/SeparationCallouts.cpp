#include "SeparationCallouts.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace NebulaApp
{
    namespace
    {
        // UTF-8 karakter sınırları (bayt dizinleri; son eleman metnin boyu).
        std::vector<size_t> CodepointStarts(const std::string& s)
        {
            std::vector<size_t> out;
            for (size_t i = 0; i < s.size(); ++i)
                if ((static_cast<unsigned char>(s[i]) & 0xC0) != 0x80) out.push_back(i);
            out.push_back(s.size());
            return out;
        }

        // Görünürlük: 0–0,45 s harfler belirir; ardından iki kez yanıp söner (0,12 s kapalı, 0,12 s açık); sonda 0,6 s söner.
        float Visibility(float age)
        {
            if (age < 0.0f || age > SeparationCallouts::Duration) return 0.0f;
            const float blink = age - 0.5f;
            if (blink >= 0.0f && blink < 0.48f && std::fmod(blink, 0.24f) < 0.12f) return 0.0f;
            const float fadeOut = SeparationCallouts::Duration - age;
            return std::clamp(fadeOut / 0.6f, 0.0f, 1.0f);
        }
    }

    void SeparationCallouts::Update(const Nebula::Scene& scene, float realDt, double simTime)
    {
        const double simDt = m_lastSim >= 0.0 && simTime >= m_lastSim ? simTime - m_lastSim : 0.0;
        m_lastSim = simTime;
        const float dt = std::min(realDt, float(simDt));
        for (Item& it : m_items) it.age += dt;
        m_items.erase(std::remove_if(m_items.begin(), m_items.end(), [](const Item& it) { return it.age > Duration; }), m_items.end());
        for (const Nebula::Entity& e : scene.Entities())
        {
            if (!e.vehicle || !e.vehicle->initialized) continue;
            const Nebula::VehicleSpec& spec = e.vehicle->spec;
            const int first = std::clamp(e.vehicle->state.firstAttached, 0, static_cast<int>(spec.stages.size()));
            auto found = m_lastFirst.find(e.id);
            if (found != m_lastFirst.end() && first > found->second)
            {
                int slot = 0;
                for (int i = found->second; i < first; ++i)
                {
                    const Nebula::StageSpec& st = spec.stages[static_cast<size_t>(i)];
                    m_items.push_back({ st.entity, Nebula::VehicleDynamics::StageLabel(st) + " ayrıldı", 0.0f, slot++ });
                }
            }
            m_lastFirst[e.id] = first;
        }
    }

    void SeparationCallouts::Draw(ImDrawList* list, ImVec2 origin, ImVec2 size, const Nebula::Scene& scene, const FrameContext& frame,
        float dpi, ImFont* font) const
    {
        if (m_items.empty() || frame.orthographic || size.x < 2.0f || size.y < 2.0f) return;
        const double tanY = std::tan(0.5 * frame.fovYRadians), tanX = tanY * frame.aspect;
        ImGui::PushFont(font, 15.0f);   // ImGui ölçeklenmemiş boyut (DPI ölçeğini kendisi uygular)
        const float fontSize = ImGui::GetFontSize();
        list->PushClipRect(origin, ImVec2(origin.x + size.x, origin.y + size.y), true);
        static const char Scramble[] = "ABCDEFGHJKLMNPRSTUVXYZ0123456789#/\\<>=+";
        for (const Item& it : m_items)
        {
            const Nebula::Entity* e = nullptr;
            for (const Nebula::Entity& c : scene.Entities()) if (c.name == it.entity) { e = &c; break; }
            if (!e || !e->active) continue;
            double p[3] = { e->transform.position.x, e->transform.position.y, e->transform.position.z };
            if (e->rigidBody && e->rigidBody->simSynced) for (int k = 0; k < 3; ++k) p[k] = e->rigidBody->simPosition[k];
            const double d[3] = { p[0] - frame.origin.x, p[1] - frame.origin.y, p[2] - frame.origin.z };
            double c[3];
            for (int r = 0; r < 3; ++r) c[r] = frame.view.At(r, 0) * d[0] + frame.view.At(r, 1) * d[1] + frame.view.At(r, 2) * d[2];
            if (c[2] >= 0.0) continue;
            const double sx = c[0] / (-c[2]) / tanX, sy = c[1] / (-c[2]) / tanY;
            if (std::fabs(sx) > 1.05 || std::fabs(sy) > 1.05) continue;
            const ImVec2 anchor(origin.x + float(0.5 + 0.5 * sx) * size.x, origin.y + float(0.5 - 0.5 * sy) * size.y);

            const float vis = Visibility(it.age);
            const float lineGrow = std::clamp(it.age / 0.3f, 0.0f, 1.0f);   // kılavuz çizgi 0,3 s'de uzar
            const float fade = std::clamp((Duration - it.age) / 0.6f, 0.0f, 1.0f);
            // Yerleşim: parçadan sağ üste 45° dirsek, sonra yatay alt çizgi; yazı alt çizginin üstünde.
            const bool left = anchor.x > origin.x + size.x * 0.72f;   // sağ kenara yakınsa sola aç
            const float dir = left ? -1.0f : 1.0f;
            const float rise = (34.0f + 26.0f * float(it.slot)) * dpi;
            const ImVec2 elbow(anchor.x + dir * rise, anchor.y - rise);
            const std::vector<size_t> cps = CodepointStarts(it.text);
            const size_t count = cps.size() - 1;
            const float tracking = 1.6f * dpi;   // harf aralığı (geniş aralıklı ince yazı)
            float textWidth = 0.0f;
            for (size_t k = 0; k < count; ++k)
                textWidth += ImGui::CalcTextSize(it.text.c_str() + cps[k], it.text.c_str() + cps[k + 1]).x + tracking;
            const float runLength = textWidth + 10.0f * dpi;
            const ImVec2 end(elbow.x + dir * runLength, elbow.y);

            const ImU32 lineCol = ImGui::GetColorU32(ImVec4(0.45f, 0.85f, 1.0f, 0.85f * fade));
            const ImU32 glowCol = ImGui::GetColorU32(ImVec4(0.45f, 0.85f, 1.0f, 0.18f * fade));
            const float thin = 1.0f * dpi;
            // Ok ucu: parçada içi boş küçük halka + çizgi yönünde ok başı.
            list->AddCircle(anchor, 3.5f * dpi, lineCol, 16, thin);
            const ImVec2 legDir(dir * 0.7071f, -0.7071f);
            const ImVec2 legStart(anchor.x + legDir.x * 5.0f * dpi, anchor.y + legDir.y * 5.0f * dpi);
            const float legLen = rise * 1.41421f - 5.0f * dpi;
            const float legDrawn = legLen * std::min(lineGrow * 2.0f, 1.0f);
            const ImVec2 legEnd(legStart.x + legDir.x * legDrawn, legStart.y + legDir.y * legDrawn);
            list->AddLine(legStart, legEnd, glowCol, 3.0f * dpi);
            list->AddLine(legStart, legEnd, lineCol, thin);
            if (lineGrow > 0.5f)
            {
                const float run = runLength * (lineGrow - 0.5f) * 2.0f;
                const ImVec2 runEnd(elbow.x + dir * run, elbow.y);
                list->AddLine(elbow, runEnd, glowCol, 3.0f * dpi);
                list->AddLine(elbow, runEnd, lineCol, thin);
                if (lineGrow >= 1.0f) list->AddLine(end, ImVec2(end.x, end.y - 4.0f * dpi), lineCol, thin);   // uç çentiği
            }
            // Yazı: harfler 0,45 s içinde sırayla, son birkaç harf karışık karakterden çözülerek belirir.
            if (vis <= 0.0f) continue;
            const float reveal = std::clamp((it.age - 0.1f) / 0.35f, 0.0f, 1.0f) * float(count);
            float x = left ? end.x : elbow.x + 4.0f * dpi;
            const float y = elbow.y - fontSize - 3.0f * dpi;
            const ImU32 textCol = ImGui::GetColorU32(ImVec4(0.85f, 0.96f, 1.0f, vis));
            const ImU32 shadowCol = ImGui::GetColorU32(ImVec4(0.0f, 0.0f, 0.0f, 0.55f * vis));
            for (size_t k = 0; k < count; ++k)
            {
                const char* a = it.text.c_str() + cps[k];
                const char* b = it.text.c_str() + cps[k + 1];
                const float w = ImGui::CalcTextSize(a, b).x;
                if (float(k) < reveal)
                {
                    char tmp[2] = { 0, 0 };
                    const bool scrambled = float(k) > reveal - 3.0f && reveal < float(count) && *a != ' ';
                    if (scrambled)
                    {
                        const uint32_t hsh = uint32_t(k * 2654435761u) ^ uint32_t(it.age * 30.0f) * 40503u;
                        tmp[0] = Scramble[hsh % (sizeof(Scramble) - 1)];
                        a = tmp; b = tmp + 1;
                    }
                    list->AddText(ImVec2(x + 1.0f, y + 1.0f), shadowCol, a, b);
                    list->AddText(ImVec2(x, y), textCol, a, b);
                }
                x += w + tracking;
            }
        }
        list->PopClipRect();
        ImGui::PopFont();
    }
}

#include "GpuProfiler.h"

namespace Nebula
{
    void GpuProfiler::SetSource(GpuTimestampSource* source)
    {
        m_source = source;
        for (Slot& s : m_slots) { s.segments.clear(); s.pending = false; }
        m_at = 0;
        m_open = false;
        m_result = {};
    }

    void GpuProfiler::Mark(const char* group, const std::string& name)
    {
        if (!m_source) return;
        std::string label = std::string(group) + "/" + name;
        Slot& slot = m_slots[m_at];
        if (!m_open)
        {
            if (slot.pending) Collect(m_at);
            slot.segments.clear();
            slot.generation = m_generation;
            m_source->BeginSlot(m_at);
            m_open = true;
        }
        else if (!slot.segments.empty() && slot.segments.back().label == label) return;
        m_source->Stamp(m_at, slot.segments.size());
        slot.segments.push_back({ std::move(label) });
    }

    void GpuProfiler::Count(uint64_t draws, uint64_t triangles)
    {
        if (!m_open) return;
        Segment& s = m_slots[m_at].segments.back();
        s.draws += draws;
        s.triangles += triangles;
    }

    void GpuProfiler::EndFrame()
    {
        if (!m_source || !m_open) return;
        m_source->Stamp(m_at, m_slots[m_at].segments.size());   // son etiketin bitişi
        m_source->EndSlot(m_at);
        m_slots[m_at].pending = true;
        m_open = false;
        m_at = (m_at + 1) % RingSize;
    }

    void GpuProfiler::Reset()
    {
        ++m_generation;
        m_result = {};
    }

    void GpuProfiler::Collect(size_t index)
    {
        Slot& slot = m_slots[index];
        slot.pending = false;
        const size_t count = slot.segments.size();
        if (!m_source->Read(index, count + 1, m_times) || m_times.size() != count + 1 || slot.generation != m_generation) return;
        for (size_t i = 0; i < count; ++i)
        {
            GpuProfileEntry& e = m_result.entries[slot.segments[i].label];
            e.milliseconds += m_times[i + 1] - m_times[i];
            e.draws += slot.segments[i].draws;
            e.triangles += slot.segments[i].triangles;
        }
        ++m_result.frames;
    }
}

#pragma once
// GPU süre ölçümü: karenin süresini etikete göre böler ("arazi/Dünya", "model/ISS.glb", "ekran/Atmosphere Sky", "gölge/harita" …).
//
// Yöntem: zaman damgası sorguları (D3D11 D3D11_QUERY_TIMESTAMP + TIMESTAMP_DISJOINT; OpenGL 3.3 glQueryCounter). Etiket değiştikçe
// bir damga konur; bir etiketin süresi kendi damgasından sonrakine dek geçen süredir. GPU işleri üst üste bindirebildiği için tek
// bir küçük çizimin süresi kabadır; toplam ve büyük kalemler güvenilirdir. Sonuçlar RingSize kare geriden okunur (GPU beklenmez).
// Kapalıyken hiçbir sorgu açılmaz. API'ye özgü kısım GpuTimestampSource'tadır.

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace Nebula
{
    struct GpuProfileEntry
    {
        double milliseconds = 0.0;   // ölçülen karelerin toplamı
        uint64_t draws = 0;
        uint64_t triangles = 0;
    };

    struct GpuProfile
    {
        uint64_t frames = 0;
        std::map<std::string, GpuProfileEntry> entries;
    };

    class GpuTimestampSource
    {
    public:
        virtual ~GpuTimestampSource() = default;
        virtual void BeginSlot(size_t slot) = 0;
        virtual void Stamp(size_t slot, size_t index) = 0;
        virtual void EndSlot(size_t slot) = 0;
        // Yuvanın ilk count damgası (ms). false: ölçüm geçersiz (ör. saat frekansı değişti).
        virtual bool Read(size_t slot, size_t count, std::vector<double>& milliseconds) = 0;
    };

    class GpuProfiler
    {
    public:
        static constexpr size_t RingSize = 6;

        // source == nullptr: kapalı.
        void SetSource(GpuTimestampSource* source);
        bool Active() const { return m_source != nullptr; }
        // Bundan sonraki GPU işi bu etikete yazılır (etiket değişmediyse yeni damga konmaz).
        void Mark(const char* group, const std::string& name);
        void Count(uint64_t draws, uint64_t triangles);
        void EndFrame();
        void Reset();   // toplamı sıfırlar; daha önce gönderilmiş kareler sayılmaz
        const GpuProfile& Result() const { return m_result; }

    private:
        struct Segment { std::string label; uint64_t draws = 0, triangles = 0; };
        struct Slot { std::vector<Segment> segments; bool pending = false; uint64_t generation = 0; };
        void Collect(size_t slot);

        GpuTimestampSource* m_source = nullptr;
        Slot m_slots[RingSize];
        size_t m_at = 0;
        bool m_open = false;
        uint64_t m_generation = 0;
        GpuProfile m_result;
        std::vector<double> m_times;
    };
}

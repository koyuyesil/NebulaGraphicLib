#pragma once

// General MIDI ses arka ucu (Windows winmm, midiOut*). Varsayılan MIDI çıkışı (Windows'ta "Microsoft GS Wavetable
// Synth") notaları çalgı örnekleriyle sentezler; dosya gerekmez. Bu, gerçek (örnek tabanlı) ses arka ucu gelene kadar
// geçici çözümdür; oyun kodu yalnız Nebula::IGameAudio arayüzünü kullanır.
//
// Kanal düzeni (MIDI 16 kanal):
//   0-2  müzik (pad, arpej, bas)      3  arayüz sesleri      4  zafer/yenilgi ezgileri
//   5-8  sürekli tonlar (ses 0-3)     9  vurmalılar (GM)     10-15  tek notalar (sırayla)
// Zamanlanmış nota kapatmaları ve müzik olayları ayrı bir iş parçacığında, steady_clock ile çalınır.

#include "../../Engine/Audio/GameAudio.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <thread>

namespace NebulaApp
{
    class MidiAudio final : public Nebula::IGameAudio
    {
    public:
        MidiAudio();
        ~MidiAudio() override;
        MidiAudio(const MidiAudio&) = delete;
        MidiAudio& operator=(const MidiAudio&) = delete;

        bool Available() const { return m_device != nullptr; }
        const std::string& DeviceName() const { return m_deviceName; }

        void PlayNote(int instrument, int note, int velocity, float seconds) override;
        void StartTone(int voice, int instrument, int note, int velocity) override;
        void StopTone(int voice) override;
        void StopAllTones() override;
        void PlayEffect(const std::string& name) override;
        void PlayMusic(const std::string& track) override;
        void SetVolumes(float master, float music) override;

    private:
        using Clock = std::chrono::steady_clock;

        void Send(uint32_t message);                                   // kilit tutulurken çağrılır
        void SendNow(uint32_t message);
        void Schedule(Clock::time_point at, uint32_t message);
        // Bir notayı at anında çalar, seconds sonra kapatır (program değişimi önceden gönderilir).
        void ScheduleNote(Clock::time_point at, int channel, int note, int velocity, float seconds);
        void ScheduleMusicLoop(Clock::time_point start);
        void ApplyVolumes();
        void Worker();

        void* m_device = nullptr;   // HMIDIOUT
        std::string m_deviceName;
        std::mutex m_mutex;
        std::condition_variable m_wake;
        std::multimap<Clock::time_point, uint32_t> m_queue;
        std::thread m_thread;
        bool m_quit = false;

        std::string m_track;
        Clock::time_point m_nextLoop{};
        Clock::time_point m_lastClick{};
        uint64_t m_musicGeneration = 0;           // müzik değişince eski olaylar atılır
        std::multimap<Clock::time_point, std::pair<uint64_t, uint32_t>> m_musicQueue;
        int m_oneShotChannel = 10;
        int m_toneNote[4] = { -1, -1, -1, -1 };
        float m_master = 1.0f, m_music = 0.7f;
    };
}

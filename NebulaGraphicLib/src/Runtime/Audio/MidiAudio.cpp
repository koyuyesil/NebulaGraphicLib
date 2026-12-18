#include "MidiAudio.h"

#include <algorithm>
#include <cmath>
#include <vector>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#endif

namespace NebulaApp
{
    namespace
    {
        // MIDI 1.0 kısa iletileri (MIDI Manufacturers Association, "MIDI 1.0 Detailed Specification", 1996).
        uint32_t NoteOn(int ch, int note, int vel) { return 0x90u | (ch & 15) | ((note & 127) << 8) | ((vel & 127) << 16); }
        uint32_t NoteOff(int ch, int note) { return 0x80u | (ch & 15) | ((note & 127) << 8); }
        uint32_t Program(int ch, int program) { return 0xC0u | (ch & 15) | ((program & 127) << 8); }
        uint32_t Control(int ch, int cc, int value) { return 0xB0u | (ch & 15) | ((cc & 127) << 8) | ((value & 127) << 16); }

        constexpr int ChPad = 0, ChArp = 1, ChBass = 2, ChUi = 3, ChJingle = 4, ChTone0 = 5, ChDrums = 9;
        constexpr int CcVolume = 7, CcAllNotesOff = 123;

        // GM programları (0 tabanlı).
        constexpr int GmCelesta = 8, GmGlockenspiel = 9, GmWoodblock = 115, GmFingerBass = 33, GmStrings = 48, GmBrass = 61,
            GmSquare = 80, GmWarmPad = 89, GmCrystal = 98;

        struct ChordStep
        {
            int root;          // bas notası
            int tones[3];      // akor notaları
        };
    }

    MidiAudio::MidiAudio()
    {
#if defined(_WIN32)
        HMIDIOUT out = nullptr;
        if (midiOutOpen(&out, MIDI_MAPPER, 0, 0, CALLBACK_NULL) == MMSYSERR_NOERROR)
        {
            m_device = out;
            MIDIOUTCAPSW caps{};
            if (midiOutGetDevCapsW(0, &caps, sizeof(caps)) == MMSYSERR_NOERROR)
            {
                const int n = WideCharToMultiByte(CP_UTF8, 0, caps.szPname, -1, nullptr, 0, nullptr, nullptr);
                if (n > 1)
                {
                    m_deviceName.resize(static_cast<size_t>(n - 1));
                    WideCharToMultiByte(CP_UTF8, 0, caps.szPname, -1, m_deviceName.data(), n, nullptr, nullptr);
                }
            }
            std::lock_guard<std::mutex> lock(m_mutex);
            ApplyVolumes();
        }
#endif
        if (m_device) m_thread = std::thread([this] { Worker(); });
    }

    MidiAudio::~MidiAudio()
    {
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_quit = true;
        }
        m_wake.notify_all();
        if (m_thread.joinable()) m_thread.join();
#if defined(_WIN32)
        if (m_device)
        {
            for (int ch = 0; ch < 16; ++ch) midiOutShortMsg(static_cast<HMIDIOUT>(m_device), Control(ch, CcAllNotesOff, 0));
            midiOutReset(static_cast<HMIDIOUT>(m_device));
            midiOutClose(static_cast<HMIDIOUT>(m_device));
        }
#endif
    }

    void MidiAudio::Send(uint32_t message)
    {
#if defined(_WIN32)
        if (m_device) midiOutShortMsg(static_cast<HMIDIOUT>(m_device), message);
#else
        (void)message;
#endif
    }

    void MidiAudio::SendNow(uint32_t message)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        Send(message);
    }

    void MidiAudio::Schedule(Clock::time_point at, uint32_t message)
    {
        m_queue.emplace(at, message);
    }

    void MidiAudio::ScheduleNote(Clock::time_point at, int channel, int note, int velocity, float seconds)
    {
        const auto length = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<float>(std::max(seconds, 0.02f)));
        if (at <= Clock::now()) Send(NoteOn(channel, note, velocity));
        else Schedule(at, NoteOn(channel, note, velocity));
        Schedule(at + length, NoteOff(channel, note));
    }

    void MidiAudio::ApplyVolumes()
    {
        const int sfx = static_cast<int>(std::lround(127.0f * std::clamp(m_master, 0.0f, 1.0f)));
        const int music = static_cast<int>(std::lround(127.0f * std::clamp(m_master * m_music, 0.0f, 1.0f)));
        for (int ch = 0; ch < 16; ++ch) Send(Control(ch, CcVolume, ch <= ChBass ? music : sfx));
    }

    void MidiAudio::SetVolumes(float master, float music)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_master = master;
        m_music = music;
        ApplyVolumes();
    }

    void MidiAudio::PlayNote(int instrument, int note, int velocity, float seconds)
    {
        if (!m_device) return;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            const int ch = m_oneShotChannel;
            m_oneShotChannel = m_oneShotChannel >= 15 ? 10 : m_oneShotChannel + 1;
            Send(Program(ch, instrument));
            ScheduleNote(Clock::now(), ch, note, std::clamp(velocity, 1, 127), seconds);
        }
        m_wake.notify_all();
    }

    void MidiAudio::StartTone(int voice, int instrument, int note, int velocity)
    {
        if (!m_device || voice < 0 || voice > 3) return;
        std::lock_guard<std::mutex> lock(m_mutex);
        const int ch = ChTone0 + voice;
        if (m_toneNote[voice] >= 0) Send(NoteOff(ch, m_toneNote[voice]));
        Send(Program(ch, instrument));
        Send(NoteOn(ch, note, std::clamp(velocity, 1, 127)));
        m_toneNote[voice] = note;
    }

    void MidiAudio::StopTone(int voice)
    {
        if (!m_device || voice < 0 || voice > 3) return;
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_toneNote[voice] >= 0) Send(NoteOff(ChTone0 + voice, m_toneNote[voice]));
        m_toneNote[voice] = -1;
    }

    void MidiAudio::StopAllTones()
    {
        for (int v = 0; v < 4; ++v) StopTone(v);
    }

    void MidiAudio::PlayEffect(const std::string& name)
    {
        if (!m_device) return;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            const Clock::time_point t = Clock::now();
            auto ms = [&](int m) { return t + std::chrono::milliseconds(m); };
            if (name == "click")
            {
                // Tekrar sınırı: art arda gelen tıklar (ör. hızlı gezinme) 70 ms'den sık çalmaz; nota üst üste binip cızırdamaz.
                if (t - m_lastClick < std::chrono::milliseconds(70)) return;
                m_lastClick = t;
                Send(Program(ChUi, GmWoodblock));
                ScheduleNote(t, ChUi, 76, 45, 0.06f);
            }
            else if (name == "select")
            {
                Send(Program(ChUi, GmCelesta));
                ScheduleNote(t, ChUi, 72, 80, 0.15f);
                ScheduleNote(ms(70), ChUi, 79, 80, 0.25f);
            }
            else if (name == "back")
            {
                Send(Program(ChUi, GmCelesta));
                ScheduleNote(t, ChUi, 79, 70, 0.15f);
                ScheduleNote(ms(70), ChUi, 72, 70, 0.25f);
            }
            else if (name == "pickup")
            {
                Send(Program(ChUi, GmGlockenspiel));
                ScheduleNote(t, ChUi, 84, 95, 0.12f);
                ScheduleNote(ms(80), ChUi, 91, 95, 0.3f);
            }
            else if (name == "success")
            {
                // Do majör arpej (C E G C')
                Send(Program(ChJingle, GmBrass));
                const int notes[] = { 60, 64, 67, 72 };
                for (int i = 0; i < 4; ++i) ScheduleNote(ms(i * 140), ChJingle, notes[i], 100, i == 3 ? 0.9f : 0.16f);
            }
            else if (name == "fail")
            {
                // İnen minör dizi
                Send(Program(ChJingle, GmStrings));
                const int notes[] = { 67, 63, 60, 55 };
                for (int i = 0; i < 4; ++i) ScheduleNote(ms(i * 220), ChJingle, notes[i], 90, i == 3 ? 1.2f : 0.25f);
            }
            else if (name == "alarm")
            {
                Send(Program(ChUi, GmSquare));
                ScheduleNote(t, ChUi, 88, 70, 0.12f);
                ScheduleNote(ms(200), ChUi, 88, 70, 0.12f);
            }
            else if (name == "crash")
            {
                // GM vurmalılar (kanal 10): 49 crash zili, 35 bas davul, 41 alçak tom
                ScheduleNote(t, ChDrums, 49, 127, 1.0f);
                ScheduleNote(t, ChDrums, 35, 127, 0.3f);
                ScheduleNote(ms(60), ChDrums, 41, 110, 0.3f);
            }
        }
        m_wake.notify_all();
    }

    void MidiAudio::PlayMusic(const std::string& track)
    {
        if (!m_device) return;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (track == m_track) return;
            m_track = track;
            ++m_musicGeneration;
            m_musicQueue.clear();
            for (int ch = ChPad; ch <= ChBass; ++ch) Send(Control(ch, CcAllNotesOff, 0));
            if (!m_track.empty()) ScheduleMusicLoop(Clock::now() + std::chrono::milliseconds(150));
        }
        m_wake.notify_all();
    }

    void MidiAudio::ScheduleMusicLoop(Clock::time_point start)
    {
        // Basit, döngüsel ortam müziği: akor dizisi (pad), arpej ve bas. "menu": La minör - Fa - Do - Sol (vi-IV-I-V),
        // her akor 4 s. "ambient": daha seyrek, yalnız pad ve kristal notalar.
        static const ChordStep progression[] = {
            { 45, { 57, 60, 64 } },   // Am
            { 41, { 53, 57, 60 } },   // F
            { 48, { 55, 60, 64 } },   // C
            { 43, { 55, 59, 62 } },   // G
        };
        const bool ambient = m_track == "ambient";
        const double chordSeconds = ambient ? 6.0 : 4.0;
        auto at = [&](double s) { return start + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(s)); };
        auto add = [&](double s, uint32_t msg) { m_musicQueue.emplace(at(s), std::make_pair(m_musicGeneration, msg)); };
        auto note = [&](double s, int ch, int n, int vel, double len) {
            add(s, NoteOn(ch, n, vel));
            add(s + len, NoteOff(ch, n));
        };

        add(0.0, Program(ChPad, GmWarmPad));
        add(0.0, Program(ChArp, ambient ? GmCrystal : GmCelesta));
        add(0.0, Program(ChBass, GmFingerBass));
        for (int c = 0; c < 4; ++c)
        {
            const ChordStep& step = progression[c];
            const double t0 = c * chordSeconds;
            for (int tone : step.tones) note(t0, ChPad, tone, 52, chordSeconds - 0.05);
            if (ambient)
            {
                note(t0 + 1.0, ChArp, step.tones[2] + 12, 40, 1.5);
                note(t0 + 3.5, ChArp, step.tones[0] + 24, 32, 1.5);
            }
            else
            {
                note(t0, ChBass, step.root, 62, 1.9);
                note(t0 + 2.0, ChBass, step.root, 55, 1.9);
                for (int k = 0; k < 8; ++k)
                {
                    const int tone = step.tones[k % 3] + 12 + (k >= 6 ? 12 : 0);
                    note(t0 + k * 0.5, ChArp, tone, k % 2 == 0 ? 42 : 34, 0.45);
                }
            }
        }
        m_nextLoop = at(4 * chordSeconds);
    }

    void MidiAudio::Worker()
    {
        std::unique_lock<std::mutex> lock(m_mutex);
        while (!m_quit)
        {
            const Clock::time_point now = Clock::now();
            while (!m_queue.empty() && m_queue.begin()->first <= now)
            {
                Send(m_queue.begin()->second);
                m_queue.erase(m_queue.begin());
            }
            while (!m_musicQueue.empty() && m_musicQueue.begin()->first <= now)
            {
                if (m_musicQueue.begin()->second.first == m_musicGeneration) Send(m_musicQueue.begin()->second.second);
                m_musicQueue.erase(m_musicQueue.begin());
            }
            if (!m_track.empty() && now >= m_nextLoop - std::chrono::milliseconds(200)) ScheduleMusicLoop(m_nextLoop);

            Clock::time_point next = now + std::chrono::milliseconds(250);
            if (!m_queue.empty()) next = std::min(next, m_queue.begin()->first);
            if (!m_musicQueue.empty()) next = std::min(next, m_musicQueue.begin()->first);
            m_wake.wait_until(lock, next);
        }
    }
}

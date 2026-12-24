#include "SynthAudio.h"

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <xaudio2.h>
#include <xapofx.h>
#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "ole32.lib")
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

namespace NebulaApp
{
    namespace
    {
        constexpr int Rate = 44100;
        constexpr float Tau = 6.28318530718f;

        // Bir sesin tarifi: süpürülen tonlar (FM'li) + süzülmüş gürültü + alt bas; üstel sönüm.
        struct Voice
        {
            const char* name;
            float seconds;
            bool loop;
            float f0, f1, sweep;             // Hz: başlangıç, bitiş; s: süpürme sabiti
            float fmRatio, fmIndex;          // modülatör oranı ve derinliği
            float tone, toneDecay;           // genlik, s
            float noise, noiseDecay, noiseCut, noiseCutEnd;   // genlik, s, Hz
            float sub, subHz, subDecay;      // alt bas
            float attack;                    // s
            float tremolo;                   // Hz (0: yok)
            int repeat; float gap;           // vuru sayısı ve aralığı (uyarı sesleri)
        };
        const Voice Voices[] = {
            // silahlar
            { "kinetic", 0.16f, false, 210, 70, 0.03f, 1.5f, 2.0f, 0.35f, 0.04f, 0.9f, 0.035f, 5200, 900, 0.5f, 62, 0.05f, 0.001f, 0, 1, 0 },
            { "railgun", 1.3f, false, 2600, 90, 0.05f, 2.01f, 4.0f, 0.55f, 0.18f, 0.8f, 0.10f, 9000, 500, 0.9f, 46, 0.40f, 0.001f, 0, 1, 0 },
            { "plasma", 0.55f, false, 680, 150, 0.12f, 0.5f, 3.0f, 0.6f, 0.16f, 0.25f, 0.12f, 1800, 500, 0.35f, 70, 0.15f, 0.004f, 26, 1, 0 },
            { "swarm", 0.8f, false, 320, 900, 0.30f, 1.0f, 1.0f, 0.18f, 0.30f, 0.7f, 0.28f, 1200, 4200, 0.25f, 80, 0.12f, 0.015f, 0, 1, 0 },
            { "interceptor", 1.1f, false, 150, 260, 0.40f, 1.0f, 0.8f, 0.15f, 0.40f, 0.8f, 0.42f, 900, 2600, 0.4f, 55, 0.25f, 0.02f, 0, 1, 0 },
            { "net", 0.4f, false, 420, 180, 0.08f, 3.0f, 0.5f, 0.3f, 0.08f, 0.5f, 0.10f, 2600, 700, 0.2f, 90, 0.08f, 0.002f, 0, 1, 0 },
            { "emp", 1.7f, false, 60, 1400, 0.25f, 1.41f, 5.0f, 0.45f, 0.45f, 0.35f, 0.35f, 700, 6000, 0.8f, 38, 0.70f, 0.01f, 34, 1, 0 },
            { "nova", 1.8f, false, 110, 40, 0.50f, 0.51f, 6.0f, 0.6f, 0.60f, 0.3f, 0.30f, 2400, 200, 0.9f, 34, 0.90f, 0.02f, 11, 1, 0 },
            // patlama ve çarpma
            { "explosion", 2.4f, false, 90, 28, 0.20f, 0.7f, 2.0f, 0.35f, 0.30f, 1.0f, 0.55f, 3200, 110, 1.0f, 36, 0.75f, 0.002f, 0, 1, 0 },
            { "explosion_big", 3.8f, false, 70, 20, 0.40f, 0.7f, 3.0f, 0.4f, 0.60f, 1.0f, 1.10f, 2600, 70, 1.2f, 28, 1.40f, 0.003f, 0, 1, 0 },
            { "blast", 0.9f, false, 240, 50, 0.08f, 0.5f, 3.0f, 0.4f, 0.14f, 0.8f, 0.20f, 4200, 260, 0.7f, 48, 0.25f, 0.001f, 0, 1, 0 },
            { "hit", 0.35f, false, 300, 90, 0.04f, 2.7f, 3.5f, 0.5f, 0.07f, 0.8f, 0.05f, 3800, 700, 0.7f, 58, 0.12f, 0.001f, 0, 1, 0 },
            // enkaz çarpması: uzun çınlayan, uyumsuz oranlı (metal levha) alt perdeden "kozmik" vuruş; kıvılcım: kısa tık
            { "debris_hit", 1.9f, false, 196, 58, 0.30f, 1.414f, 7.0f, 0.55f, 0.55f, 0.55f, 0.07f, 2600, 220, 1.0f, 38, 0.65f, 0.001f, 7, 1, 0 },
            { "spark_hit", 0.28f, false, 2300, 1100, 0.05f, 2.76f, 3.0f, 0.28f, 0.06f, 0.35f, 0.02f, 7000, 2500, 0, 60, 0.1f, 0.001f, 0, 1, 0 },
            { "collision", 1.0f, false, 170, 60, 0.10f, 1.73f, 4.0f, 0.5f, 0.22f, 0.8f, 0.18f, 1600, 180, 1.0f, 42, 0.35f, 0.001f, 0, 1, 0 },
            { "shield_hit", 0.5f, false, 1250, 520, 0.10f, 1.5f, 2.2f, 0.5f, 0.13f, 0.2f, 0.05f, 7000, 2000, 0.25f, 95, 0.10f, 0.001f, 0, 1, 0 },
            { "shield_down", 1.2f, false, 900, 70, 0.30f, 1.33f, 3.0f, 0.6f, 0.40f, 0.35f, 0.25f, 5200, 300, 0.4f, 55, 0.30f, 0.002f, 18, 1, 0 },
            // savunma
            { "absorber", 1.1f, false, 180, 520, 0.35f, 2.0f, 1.2f, 0.5f, 0.45f, 0.1f, 0.20f, 1200, 3000, 0.4f, 65, 0.40f, 0.05f, 7, 1, 0 },
            { "flare", 0.9f, false, 900, 300, 0.10f, 1.0f, 0.4f, 0.12f, 0.15f, 0.8f, 0.09f, 6500, 1500, 0.25f, 75, 0.08f, 0.002f, 0, 4, 0.13f },
            { "smoke", 1.4f, false, 120, 80, 0.30f, 1.0f, 0.2f, 0.10f, 0.30f, 0.8f, 0.55f, 1500, 350, 0.3f, 50, 0.25f, 0.06f, 0, 1, 0 },
            { "jammer", 1.2f, false, 420, 1700, 0.45f, 3.7f, 7.0f, 0.40f, 0.50f, 0.25f, 0.40f, 5200, 1200, 0.2f, 60, 0.20f, 0.02f, 23, 1, 0 },
            // uyarı ve geri bildirim
            { "warn_missile", 0.5f, false, 1650, 1650, 1.0f, 1.0f, 0.3f, 0.45f, 0.10f, 0, 0.1f, 1000, 1000, 0, 60, 0.1f, 0.002f, 0, 3, 0.13f },
            { "warn_hull", 0.95f, false, 620, 430, 0.12f, 1.0f, 0.8f, 0.5f, 0.20f, 0, 0.1f, 1000, 1000, 0.2f, 70, 0.2f, 0.004f, 0, 2, 0.42f },
            { "warn_energy", 0.45f, false, 380, 240, 0.08f, 2.0f, 0.8f, 0.4f, 0.12f, 0, 0.1f, 1000, 1000, 0, 60, 0.1f, 0.003f, 0, 2, 0.17f },
            { "kill", 0.45f, false, 880, 1320, 0.05f, 2.0f, 0.7f, 0.45f, 0.13f, 0.12f, 0.02f, 8000, 4000, 0.4f, 82, 0.10f, 0.001f, 0, 2, 0.09f },
            { "medal", 0.9f, false, 1046, 1568, 0.10f, 3.0f, 0.5f, 0.4f, 0.32f, 0, 0.1f, 1000, 1000, 0.15f, 130, 0.2f, 0.003f, 0, 3, 0.11f },
            { "switch", 0.12f, false, 1400, 900, 0.02f, 1.0f, 0.4f, 0.3f, 0.025f, 0.3f, 0.008f, 6000, 3000, 0, 60, 0.1f, 0.001f, 0, 1, 0 },
            { "ready", 0.25f, false, 700, 1050, 0.05f, 1.0f, 0.3f, 0.3f, 0.07f, 0, 0.1f, 1000, 1000, 0, 60, 0.1f, 0.003f, 0, 1, 0 },
            // telsiz: istasyon (kalın, tok) ve drone (tiz, kısa)
            { "radio_station", 0.75f, false, 420, 340, 0.20f, 5.0f, 2.2f, 0.28f, 0.10f, 0.22f, 0.12f, 2600, 1700, 0, 60, 0.1f, 0.004f, 31, 4, 0.14f },
            { "radio_drone", 0.55f, false, 1500, 2300, 0.05f, 1.5f, 1.4f, 0.25f, 0.05f, 0.08f, 0.04f, 5000, 3000, 0, 60, 0.1f, 0.002f, 0, 4, 0.09f },
            // döngüler (tam sayı periyot: ek yeri duyulmaz)
            { "loop_engine", 2.0f, true, 58, 58, 1.0f, 0.5f, 1.8f, 0.45f, 0, 0.55f, 0, 420, 420, 0.5f, 29, 0, 0, 0, 1, 0 },
            { "loop_rcs", 1.0f, true, 110, 110, 1.0f, 1.0f, 0.2f, 0.05f, 0, 0.7f, 0, 2600, 2600, 0, 60, 0, 0, 0, 1, 0 },
            { "loop_laser", 1.0f, true, 330, 330, 1.0f, 2.0f, 2.4f, 0.40f, 0, 0.12f, 0, 6000, 6000, 0.2f, 55, 0, 0, 20, 1, 0 },
            { "loop_station", 4.0f, true, 96, 96, 1.0f, 1.5f, 0.6f, 0.28f, 0, 0.10f, 0, 500, 500, 0.35f, 48, 0, 0, 0.5f, 1, 0 },
            { "loop_static", 1.0f, true, 1900, 1900, 1.0f, 0.37f, 9.0f, 0.10f, 0, 0.6f, 0, 7000, 7000, 0, 60, 0, 0, 13, 1, 0 },
        };

        std::vector<float> Synthesize(const Voice& v)
        {
            const int n = int(v.seconds * Rate), fade = v.loop ? Rate / 10 : 0;
            std::vector<float> out(size_t(n + fade), 0.0f);
            uint32_t rng = 0x9E3779B9u;
            for (const char* c = v.name; *c; ++c) rng = (rng ^ uint8_t(*c)) * 16777619u;
            for (int r = 0; r < std::max(1, v.repeat); ++r)
            {
                const int start = int(r * v.gap * Rate);
                double phase = 0.0, mod = 0.0, sub = 0.0;
                float low = 0.0f, low2 = 0.0f;
                for (int i = 0; start + i < n + fade; ++i)
                {
                    const float t = float(i) / Rate;
                    const float k = v.loop ? 0.0f : std::exp(-t / v.sweep);
                    const float f = v.f1 + (v.f0 - v.f1) * k;
                    phase += double(f) / Rate;
                    mod += double(f * v.fmRatio) / Rate;
                    sub += double(v.subHz) / Rate;
                    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
                    const float white = float(rng) / 2147483648.0f - 1.0f;
                    const float cut = v.noiseCutEnd + (v.noiseCut - v.noiseCutEnd) * (v.loop ? 1.0f : std::exp(-t / std::max(v.noiseDecay, 1e-3f)));
                    const float a = 1.0f - std::exp(-Tau * cut / Rate);
                    low += a * (white - low);
                    low2 += a * (low - low2);
                    auto decay = [&](float d) { return v.loop ? 1.0f : std::exp(-t / std::max(d, 1e-3f)); };
                    float s = v.tone * decay(v.toneDecay) * std::sin(Tau * float(phase - std::floor(phase)) + v.fmIndex * decay(v.toneDecay) * std::sin(Tau * float(mod - std::floor(mod))));
                    s += v.noise * decay(v.noiseDecay) * low2 * 2.4f;
                    s += v.sub * decay(v.subDecay) * std::sin(Tau * float(sub - std::floor(sub)));
                    if (v.tremolo > 0.0f) s *= 0.7f + 0.3f * std::sin(Tau * v.tremolo * t);
                    if (v.attack > 0.0f) s *= std::min(1.0f, t / v.attack);
                    out[size_t(start + i)] += s;
                }
            }
            if (v.loop)
                for (int i = 0; i < fade; ++i)   // döngü ek yeri: son 0,1 s başlangıca çapraz geçişle katılır
                {
                    const float w = float(i) / fade;
                    out[size_t(i)] = out[size_t(i)] * std::sqrt(w) + out[size_t(n + i)] * std::sqrt(1.0f - w);
                }
            out.resize(size_t(n));
            for (float& s : out) s = std::tanh(1.1f * s) * 0.8f;   // yumuşak doyum
            if (!v.loop)
                for (int i = 0, m = std::min(n, Rate / 100); i < m; ++i) out[size_t(n - 1 - i)] *= float(i) / m;   // tıkırtısız bitiş
            return out;
        }
    }

    std::vector<float> SynthAudio::Render(const std::string& name)
    {
        for (const Voice& v : Voices) if (name == v.name) return Synthesize(v);
        return {};
    }

    std::vector<std::string> SynthAudio::CueNames()
    {
        std::vector<std::string> out;
        for (const Voice& v : Voices) if (!v.loop) out.push_back(v.name);
        return out;
    }

    std::vector<std::string> SynthAudio::LoopNames()
    {
        std::vector<std::string> out;
        for (const Voice& v : Voices) if (v.loop) out.push_back(v.name);
        return out;
    }

#if defined(_WIN32)
    struct SynthAudio::Impl
    {
        static constexpr int OneShots = 24, Loops = 8;
        IXAudio2* engine = nullptr;
        IXAudio2MasteringVoice* master = nullptr;
        IXAudio2SourceVoice* shots[OneShots] = {};
        IXAudio2SourceVoice* loops[Loops] = {};
        std::string loopName[Loops];
        std::map<std::string, std::vector<float>> bank;
        int next = 0;
        UINT32 channels = 2;
        bool com = false;

        bool Open()
        {
            const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            com = SUCCEEDED(hr);   // RPC_E_CHANGED_MODE: COM zaten başka kipte açık, kullanılabilir
            if (FAILED(XAudio2Create(&engine, 0, XAUDIO2_DEFAULT_PROCESSOR)) || FAILED(engine->CreateMasteringVoice(&master))) return false;
            XAUDIO2_VOICE_DETAILS d{};
            master->GetVoiceDetails(&d);
            channels = d.InputChannels;
            // Sınırlayıcı: üst üste binen patlamalar kırpılmasın.
            IUnknown* limiter = nullptr;
            if (SUCCEEDED(CreateFX(__uuidof(FXMasteringLimiter), &limiter)))
            {
                XAUDIO2_EFFECT_DESCRIPTOR fx{ limiter, TRUE, channels };
                XAUDIO2_EFFECT_CHAIN chain{ 1, &fx };
                master->SetEffectChain(&chain);
                limiter->Release();
            }
            WAVEFORMATEX w{};
            w.wFormatTag = WAVE_FORMAT_IEEE_FLOAT; w.nChannels = 1; w.nSamplesPerSec = Rate; w.wBitsPerSample = 32;
            w.nBlockAlign = 4; w.nAvgBytesPerSec = Rate * 4;
            for (IXAudio2SourceVoice*& v : shots) if (FAILED(engine->CreateSourceVoice(&v, &w, 0, 4.0f))) return false;
            for (IXAudio2SourceVoice*& v : loops) if (FAILED(engine->CreateSourceVoice(&v, &w, 0, 4.0f))) return false;
            for (const Voice& v : Voices) bank[v.name] = Synthesize(v);
            return true;
        }
        ~Impl()
        {
            if (engine) engine->StopEngine();
            for (IXAudio2SourceVoice* v : shots) if (v) v->DestroyVoice();
            for (IXAudio2SourceVoice* v : loops) if (v) v->DestroyVoice();
            if (master) master->DestroyVoice();
            if (engine) engine->Release();
            if (com) CoUninitialize();
        }
        void Pan(IXAudio2SourceVoice* v, float pan)
        {
            float m[8] = {};
            const float th = (std::clamp(pan, -1.0f, 1.0f) + 1.0f) * 0.785398163f;
            if (channels == 1) m[0] = 1.0f;
            else { m[0] = std::cos(th); m[1] = std::sin(th); }
            if (channels <= 8) v->SetOutputMatrix(nullptr, 1, channels, m);
        }
        void Submit(IXAudio2SourceVoice* v, const std::vector<float>& wave, bool loop)
        {
            XAUDIO2_BUFFER b{};
            b.AudioBytes = UINT32(wave.size() * sizeof(float));
            b.pAudioData = reinterpret_cast<const BYTE*>(wave.data());
            b.Flags = XAUDIO2_END_OF_STREAM;
            b.LoopCount = loop ? XAUDIO2_LOOP_INFINITE : 0;
            v->SubmitSourceBuffer(&b);
        }
    };
#else
    struct SynthAudio::Impl {};
#endif

    SynthAudio::SynthAudio()
    {
#if defined(_WIN32)
        auto impl = std::make_unique<Impl>();
        if (impl->Open()) m_impl = std::move(impl);   // ses aygıtı yoksa yalnız MIDI kalır
#endif
    }

    SynthAudio::~SynthAudio() = default;

    bool SynthAudio::Available() const { return m_impl != nullptr; }

    void SynthAudio::SetVolumes(float master, float music)
    {
        m_midi.SetVolumes(master, music);
        m_master = master;
        SetEffectsVolume(m_effects);
    }

    void SynthAudio::SetEffectsVolume(float volume)
    {
        m_effects = std::clamp(volume, 0.0f, 1.0f);
#if defined(_WIN32)
        if (m_impl) m_impl->master->SetVolume(m_master * m_effects);
#endif
    }

    void SynthAudio::StopAllTones()
    {
        m_midi.StopAllTones();
        for (int i = 0; i < 8; ++i) SetLoop(i, "", 0.0f, 0.0f, 1.0f);
    }

    void SynthAudio::PlayCue([[maybe_unused]] const char* name, [[maybe_unused]] float gain, [[maybe_unused]] float pan, [[maybe_unused]] float pitch)
    {
#if defined(_WIN32)
        if (!m_impl || gain <= 0.004f) return;
        const auto it = m_impl->bank.find(name);
        if (it == m_impl->bank.end()) return;
        // Boş ses; yoksa sıradaki (en eski) kesilir.
        IXAudio2SourceVoice* v = nullptr;
        for (int i = 0; i < Impl::OneShots && !v; ++i)
        {
            XAUDIO2_VOICE_STATE s{};
            IXAudio2SourceVoice* c = m_impl->shots[(m_impl->next + i) % Impl::OneShots];
            c->GetState(&s, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (s.BuffersQueued == 0) { v = c; m_impl->next = (m_impl->next + i + 1) % Impl::OneShots; }
        }
        if (!v) { v = m_impl->shots[m_impl->next]; m_impl->next = (m_impl->next + 1) % Impl::OneShots; }
        v->Stop();
        v->FlushSourceBuffers();
        v->SetVolume(std::min(gain, 1.5f));
        v->SetFrequencyRatio(std::clamp(pitch, 0.25f, 4.0f));
        m_impl->Pan(v, pan);
        m_impl->Submit(v, it->second, false);
        v->Start();
#endif
    }

    void SynthAudio::SetLoop([[maybe_unused]] int channel, [[maybe_unused]] const char* name, [[maybe_unused]] float gain, [[maybe_unused]] float pan, [[maybe_unused]] float pitch)
    {
#if defined(_WIN32)
        if (!m_impl || channel < 0 || channel >= Impl::Loops) return;
        IXAudio2SourceVoice* v = m_impl->loops[channel];
        std::string& current = m_impl->loopName[channel];
        if (gain <= 0.004f || !name || !name[0])
        {
            if (!current.empty()) { v->Stop(); v->FlushSourceBuffers(); current.clear(); }
            return;
        }
        if (current != name)
        {
            const auto it = m_impl->bank.find(name);
            if (it == m_impl->bank.end()) return;
            v->Stop();
            v->FlushSourceBuffers();
            m_impl->Submit(v, it->second, true);
            v->Start();
            current = name;
        }
        v->SetVolume(std::min(gain, 1.5f));
        v->SetFrequencyRatio(std::clamp(pitch, 0.25f, 4.0f));
        m_impl->Pan(v, pan);
#endif
    }
}

#pragma once

// Yordamsal ses arka ucu: savaş, motor ve istasyon sesleri başlangıçta dalga biçimi olarak üretilir (ses dosyası yok) ve
// XAudio2 ile karıştırılır; müzik, notalar ve arayüz ezgileri MidiAudio'dan gelir. Kaynak: Microsoft, "XAudio2 Programming
// Guide" (SubmitSourceBuffer, SetOutputMatrix, XAPOFX FXMasteringLimiter).
// Üretim: toplamalı ve frekans modülasyonlu sentez (Chowning 1973), tek kutuplu süzgeçten geçen beyaz gürültü, üstel zarf.
// Boşlukta ses yayılmaz: bu sesler oyuncunun kumanda geri bildirimidir (kurgu), uzaklıkla azalma da oyun kuralıdır.
// Pan eşit güç yasasıyla: L = cos θ, R = sin θ, θ = (pan + 1) π / 4.

#include "MidiAudio.h"

#include <memory>
#include <string>
#include <vector>

namespace NebulaApp
{
    class SynthAudio final : public Nebula::IGameAudio
    {
    public:
        SynthAudio();
        ~SynthAudio() override;
        SynthAudio(const SynthAudio&) = delete;
        SynthAudio& operator=(const SynthAudio&) = delete;

        bool Available() const;                  // XAudio2 çıkışı açıldı mı (yoksa yalnız MIDI)
        // Sentezlenmiş dalga (test): adı bilinmiyorsa boş. 44 100 Hz, mono, [−1, 1].
        static std::vector<float> Render(const std::string& name);
        static std::vector<std::string> CueNames();
        static std::vector<std::string> LoopNames();

        void PlayNote(int instrument, int note, int velocity, float seconds) override { m_midi.PlayNote(instrument, note, velocity, seconds); }
        void StartTone(int voice, int instrument, int note, int velocity) override { m_midi.StartTone(voice, instrument, note, velocity); }
        void StopTone(int voice) override { m_midi.StopTone(voice); }
        void StopAllTones() override;
        void PlayEffect(const std::string& name) override { m_midi.PlayEffect(name); }
        void PlayMusic(const std::string& track) override { m_midi.PlayMusic(track); }
        void SetVolumes(float master, float music) override;
        void PlayCue(const char* name, float gain, float pan, float pitch) override;
        void SetLoop(int channel, const char* name, float gain, float pan, float pitch) override;
        void SetEffectsVolume(float volume) override;

    private:
        struct Impl;
        MidiAudio m_midi;
        std::unique_ptr<Impl> m_impl;
        float m_master = 1.0f, m_effects = 1.0f;
    };
}

#pragma once

// Oyun sesi arayüzü. Motor ve betikler yalnız bu arayüzü görür; arka uç değiştirilebilir:
//  - şimdi: General MIDI sentezleyicisi (Runtime/Audio/MidiAudio, Windows winmm),
//  - sonra: örnek tabanlı gerçek ses (dosyadan dalga biçimi, 3B konumsal ses).
// Notalar MIDI numarasıdır (60 = orta Do, A4 = 69 = 440 Hz), şiddet 1-127, çalgı General MIDI program numarası (0-127).

#include <string>

namespace Nebula
{
    class IGameAudio
    {
    public:
        virtual ~IGameAudio() = default;

        // Tek nota: seconds sonra kendiliğinden susar.
        virtual void PlayNote(int instrument, int note, int velocity, float seconds) = 0;
        // Sürekli ton (motor uğultusu gibi): voice 0-3; aynı sese yeni ton önceki tonu keser.
        virtual void StartTone(int voice, int instrument, int note, int velocity) = 0;
        virtual void StopTone(int voice) = 0;
        virtual void StopAllTones() = 0;
        // Hazır ses efektleri: click, select, back, pickup, success, fail, alarm, crash.
        virtual void PlayEffect(const std::string& name) = 0;

        // Sentezlenmiş efektler (Runtime/Audio/SynthAudio). gain [0, 1.5], pan [−1 sol, 1 sağ], pitch oran. Desteklemeyen arka uç susar.
        virtual void PlayCue(const char* /*name*/, float /*gain*/, float /*pan*/, float /*pitch*/) {}
        // Sürekli ses (motor, lazer, istasyon): kanal 0-7; her kare yeniden ayarlanır, gain 0 susturur.
        virtual void SetLoop(int /*channel*/, const char* /*name*/, float /*gain*/, float /*pan*/, float /*pitch*/) {}
        virtual void SetEffectsVolume(float /*volume*/) {}

        // Müzik: hazır parça adı ("menu", "ambient") ya da boş dize (sus).
        virtual void PlayMusic(const std::string& track) = 0;
        // Ses düzeyleri [0, 1].
        virtual void SetVolumes(float master, float music) = 0;
    };
}

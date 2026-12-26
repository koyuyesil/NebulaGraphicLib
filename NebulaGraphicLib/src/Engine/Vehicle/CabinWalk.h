#pragma once

// Gezilebilir araç içi (Scene.h CabinComponent): pilot koltuktan kalkar, kabinde yürür, başka koltuğa oturur, ışıkları değiştirir.
//
//  - Eksen: kabin çerçevesi (sağ, yukarı, ileri), kökeni aracın kökeni; ileri ve yukarı CockpitComponent'ten, sağ = ileri × yukarı.
//  - Hareket kinematiktir: zemindeki nokta, eksenlere koşut dikdörtgenlerin birleşiminde kalır. Bir eksen engellenirse öteki
//    eksen ilerler (duvar boyunca kayma; Ericson, "Real-Time Collision Detection", 2005, §5.1: nokta–AABB sınaması).
//  - Hız üstel yaklaşmayla değişir (zaman sabiti 1/10 s, kare hızından bağımsız).
//  - Araç yörüngede ağırlıksızdır: pilot KURGU manyetik tabanlı ayakkabıyla zemine basar; yapay yerçekimi modellenmez. Pilotun
//    kütlesi aracınkine dahildir, yürümenin araca tepkisi yok sayılır (80 kg / 4000 kg, iç kuvvet: kütle merkezi değişmez).
//  - Bütün istekler VehicleCommand'dan gelir (insan, betik, otonomi, dış yapay zekâ aynı yol).

#include "../Control/VehicleControl.h"
#include "../Scene/Scene.h"

namespace Nebula
{
    namespace CabinWalk
    {
        constexpr float WalkSpeed = 1.5f;      // m/s
        constexpr float UseReach = 0.8f;       // m: koltuğun önündeki basma noktasına (CabinSeat::stand) uzaklık

        // Kabin çerçevesi → gövde ekseni (birim sütunlar).
        void Axes(const CockpitComponent& cockpit, float right[3], float up[3], float forward[3]);
        void ToBody(const CockpitComponent& cockpit, const float cabin[3], float body[3]);

        void Reset(CabinComponent& cabin);
        // Kaptan koltuğunda (ya da kabin yok): araç kumandası pilottadır.
        inline bool Piloting(const Entity& e) { return !e.cabin || e.cabin->seats.empty() || e.cabin->seat == 0; }
        // Oturulan koltuktan büyük ekrandaki oyun oynanıyor.
        inline bool AtConsole(const CabinComponent& c)
        {
            return c.seat > 0 && c.seat < static_cast<int>(c.seats.size()) && c.seats[static_cast<size_t>(c.seat)].consoleFovDeg > 0.0f;
        }
        // Kaptan koltuğuna hemen dön (dış kameraya geçiş, araç kaybı).
        inline void ReturnToPilot(CabinComponent& cabin) { if (!cabin.seats.empty()) cabin.seat = 0; }

        // Ayaktayken uzanılan koltuk (−1: yok).
        int SeatInReach(const CabinComponent& cabin);
        bool Walkable(const CabinComponent& cabin, float right, float forward);

        // Bir kare. Kalkma/oturma olduysa true.
        bool Update(CabinComponent& cabin, const VehicleCommand& command, float dt);

        // Büyük ekrandaki oyun: kabinde oynanabilen koltuk yoksa çalışmaz. Olanlar PaddleGame::events'te.
        void UpdateGame(CabinComponent& cabin, const VehicleCommand& command, double dt);
        // Arkadan bakan kamera: gözden `back` yönünde (kabin ekseni, birim) en çok `reach` m; oda kutusunun içinde kalan uzaklık.
        float CameraReach(const CabinComponent& cabin, const float from[3], const float back[3], float reach);

        // Gözün kabin çerçevesindeki yeri (yumuşatılmış).
        inline const float* Eye(const CabinComponent& cabin) { return cabin.eye; }
    }
}

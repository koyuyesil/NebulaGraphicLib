#pragma once

// Motorun temel vektör tipleri. Bağımlılıksız; geometri, sahne ve görüntüleme katmanları bunu kullanır.
// İşlemler (toplama, nokta/çapraz çarpım...) ayrı başlıktadır (ViewerMath.h); böylece kendi yerel yardımcılarını
// tanımlayan çeviri birimlerinde ADL belirsizliği oluşmaz.

namespace Nebula::Math
{
    struct Vec3 { float x{}, y{}, z{}; };
    struct Vec2 { float x{}, y{}; };
    // Çift duyarlıklı konum (dünya koordinatı). float'ın 24 bitlik anlamlı kısmı 1000 km'de ~6 cm adım verir; Ay ve
    // gezegen ölçeğinde konumlar double tutulur, GPU'ya kameraya göreli (küçük) float farklar gider (Cozzi & Ring,
    // "3D Engine Design for Virtual Globes", §5.4 "Rendering Relative to Eye"; Unreal Engine 5 "Large World Coordinates").
    struct DVec3
    {
        double x{}, y{}, z{};
        DVec3() = default;
        constexpr DVec3(double x_, double y_, double z_) : x(x_), y(y_), z(z_) {}
        constexpr DVec3(const Vec3& v) : x(v.x), y(v.y), z(v.z) {}   // float → double kayıpsız: örtük
    };
}

#pragma once

// Editör kamerası: hedef etrafında yörünge (yaw/pitch/mesafe), perspektif veya ortografik izdüşüm.
// Hedef dünya koordinatında double tutulur. Sahne çizimi kameraya göreli yapılır (göz orijinde, RelativeView;
// Cozzi & Ring §5.4): GPU'ya giden konumlar (dünya − göz) farkıdır, büyük koordinatlarda float titremesi olmaz.
// View() dünya uzayı float görüşüdür; yalnız orijin yakınında çalışan simülasyonlar (galaksi, dalga) için.

#include "../../Engine/Math/ViewerMath.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace NebulaApp
{
    struct OrbitCamera
    {
        static constexpr float DegToRad = 3.14159265358979323846f / 180.0f;
        static constexpr float MinDistance = 0.2f;
        // Cislunar sahneleri (Dünya–Ay ≈ 384 Mm) için kamera uzaklığı.
        static constexpr float MaxDistance = 1.0e13f;   // m (Güneş sistemi görünümü: ~67 AU; çizim kameraya göreli)
        // Otomatik kadrajın sınırı: gök cisimli sahnelerde (AU uzaklıkta gezegenler) kadraj yakın sahnede kalır.
        static constexpr float FrameMaxDistance = 2000000000.0f;

        DVec3 target{ 0, 0, 0 };
        float distance = 4.5f;
        float yawDeg = 35.0f;
        float pitchDeg = 22.0f;
        float fovDeg = 50.0f;
        bool orthographic = false;
        // Takip (SceneRuntime::FollowCamera): hedef nesneye kilitlidir; yalnız takip başlarken/hedef değişirken kalan
        // fark üstel olarak sönümlenir. Sabit hızda gecikme yoktur (eski alçak geçiren takip v/8 kadar geride kalıyordu).
        uint32_t followId = 0;
        Vec3 followOffset{ 0, 0, 0 };
        // Kokpit (birinci şahıs, SceneRuntime::FollowCamera): göz = target − firstForward·distance; bakış ve yukarı yönü
        // araçtan gelir (yuvarlanma dahil). yawDeg/pitchDeg bu kipte başın gövdeye göre dönüşüdür.
        bool firstPerson = false;
        Vec3 firstForward{ 0, 0, -1 };
        Vec3 firstUp{ 0, 1, 0 };
        // Gövdeye bağlı takip (savaş aracı, SceneRuntime::FollowCamera): yawDeg/pitchDeg dünya yerine aracın yumuşatılmış
        // eksenlerine göredir; yaw 0 = tam arkada. Ufuk yuvarlanmayı da izler.
        static constexpr float ChaseFovDeg = 62.0f;   // geniş açı: hız hissi ve çevre görüşü (gerçek ölçek ayarı uygulanmaz)
        bool chase = false;
        float chaseSavedFovDeg = 50.0f;               // kipten çıkınca geri verilir
        Vec3 chaseBack{ 0, 0, 1 }, chaseUp{ 0, 1, 0 };
        // Haritada bakış açıları sahne eksenleri yerine bu eksenlere göredir (Camera/MapView: yıldızlara sabit ya da yörüngeyle dönen).
        bool framed = false;
        Vec3 frameX{ 1, 0, 0 }, frameY{ 0, 1, 0 }, frameZ{ 0, 0, 1 };
        bool insideHead = true;                       // kabinde: kamera pilotun başının içinde ya da çok yakınında (miğfer çizilmez)
        bool cabin = false;                           // gezilebilir kabinde birinci şahıs görünüm (fare: aşağı sürükle = aşağı bak)
        int cabinSeat = 0;                            // son görülen koltuk (CabinComponent; −1 ayakta): oturunca bakış koltuğun yönüne döner
        float savedYawDeg = 0.0f, savedPitchDeg = 0.0f, savedFovDeg = 50.0f, savedDistance = 4.5f;   // kokpitten dönüş için

        // Gözün hedefe göre konumu (göz − hedef).
        Vec3 Offset() const
        {
            if (firstPerson) return firstForward * -distance;
            const float yaw = yawDeg * DegToRad;
            const float pitch = pitchDeg * DegToRad;
            const Vec3 offset{ std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw) };
            if (chase) return (Cross(chaseUp, chaseBack) * offset.x + chaseUp * offset.y + chaseBack * offset.z) * distance;
            if (framed) return (frameX * offset.x + frameY * offset.y + frameZ * offset.z) * distance;
            return offset * distance;
        }
        Vec3 Up() const { return firstPerson ? firstUp : chase ? chaseUp : framed ? frameY : Vec3{ 0, 1, 0 }; }
        // Bakış yönü (birim).
        Vec3 Forward() const { return Normalize(Offset() * -1.0f); }
        DVec3 EyeWorld() const { return target + DVec3(Offset()); }
        // Dünya uzayı float göz (orijin yakınındaki simülasyonlar için).
        Vec3 Eye() const { return ToFloat(EyeWorld()); }

        // Dünya uzayı görüşü (float; büyük koordinatlarda duyarlık kaybeder).
        Mat4 View() const { return Mat4::LookAt(Eye(), ToFloat(target), Up()); }
        // Kameraya göreli görüş: göz orijinde, yalnız dönme. Model matrisleri (konum − EyeWorld()) ile kurulur.
        Mat4 RelativeView() const { return Mat4::LookAt(Vec3{ 0, 0, 0 }, Offset() * -1.0f, Up()); }

        float NearPlane() const { return firstPerson ? 0.05f : std::max(0.01f, distance * 0.01f); }
        float FarPlane(float sceneRadius) const { return distance * 2.0f + sceneRadius * 4.0f + 50.0f; }

        Mat4 Projection(float aspect, float sceneRadius) const
        {
            const float nearPlane = NearPlane();
            const float farPlane = FarPlane(sceneRadius);
            if (orthographic)
            {
                const float halfHeight = distance * std::tan(fovDeg * DegToRad * 0.5f);
                return Mat4::Orthographic(halfHeight, aspect, nearPlane, farPlane);
            }
            return Mat4::Perspective(fovDeg * DegToRad, aspect, nearPlane, farPlane);
        }

        // Verilen yarıçaptaki küreyi görüş açısına sığdıracak mesafe.
        void Frame(float radius)
        {
            const float halfFov = std::max(5.0f, fovDeg) * DegToRad * 0.5f;
            distance = std::clamp(radius / std::sin(halfFov) * 1.6f, 0.5f, FrameMaxDistance);
        }
    };
}

#pragma once

// İnsan biçimli iskelet: katı parçalardan kurulu karakterin (zırhlı uzay giysisi) duruşu. Sahne ve araçtan bağımsızdır; kabin içi
// yürüyüşte (Vehicle/CabinCrew) kullanılır, yüzeyde yürüyen karaktere de uygulanabilir.
//
//  - Çerçeve: karakterin sağı +X, yukarısı +Y, önü −Z; köken iki ayağın ortasında, zeminde. Her parçanın kökeni eklemidir; uzuv parçaları
//    eklemden −Y yönünde uzanır.
//  - İleri kinematik: kalça → gövde → baş ve omuzlar (Parent, "Computer Animation: Algorithms and Techniques", 3. bs. 2012, böl. 5.2).
//  - Ters kinematik: kol ve bacak iki kemikli zincir, çözüm kosinüs teoremiyle kapalı biçimde (Parent §5.3.1); diz öne, dirsek arkaya bakar.
//  - Yürüyüş: basma (döngünün %60'ı) ve salınım evreleri (Perry & Burnfield, "Gait Analysis", 2. bs. 2010, böl. 1). Basan ayak gövdeye göre
//    yürüme hızıyla geri gider, yani zeminde kaymaz; evre alınan yolla ilerler (WalkCycle).

#include <string>

namespace Nebula
{
    enum class BodyPart : int
    {
        Hips = 0, Chest, Head, UpperArmLeft, UpperArmRight, ForearmLeft, ForearmRight, HandLeft, HandRight,
        ThighLeft, ThighRight, ShinLeft, ShinRight, FootLeft, FootRight, Handheld, Count
    };
    const char* BodyPartName(BodyPart part);         // dosyadaki ad ("hips", "chest", …)
    bool BodyPartFromName(const std::string& name, BodyPart& out);

    namespace Humanoid
    {
        // Ölçüler (m). Göz yerden 1,62 m; miğferle boy ~1,82 m.
        constexpr float HipHeight = 0.94f, HipHalf = 0.095f, Thigh = 0.44f, Shin = 0.41f, Ankle = 0.09f;
        constexpr float Waist = 0.10f, NeckAboveWaist = 0.42f, ShoulderAboveWaist = 0.34f, ShoulderHalf = 0.215f;
        constexpr float UpperArm = 0.28f, Forearm = 0.26f;
        constexpr float EyeAboveNeck = 0.16f, EyeAhead = 0.10f;
        constexpr float StrideCycle = 1.05f;          // m: tam hızda bir döngüde (iki adım) alınan yol

        struct Pose
        {
            float R[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };   // satır düzeni: parça → karakter
            float x[3] = { 0, 0, 0 };
        };
        struct Input
        {
            float sit = 0.0f;                         // 0 ayakta, 1 oturur (arası geçiş)
            float eyeHeight = 1.62f;                  // m: gözün zeminden yüksekliği (oturunca koltuktan)
            float phase = 0.0f;                       // yürüyüş evresi [0, 1)
            float travel[2] = { 0.0f, 0.0f };         // yürüme hızı / en yüksek hız (sağ, ön)
            float headYawDeg = 0.0f, headPitchDeg = 0.0f;   // gövdeye göre (+ sola, + yukarı)
            float breath = 0.0f;                      // rad: nefes evresi
            float grip = 0.0f;                        // 0…1: eller önde, avuçlar birbirine bakar (kumanda tutuşu)
            float handsSeated[2][3] = { { -0.31f, 0.76f, -0.20f }, { 0.31f, 0.76f, -0.20f } };   // otururken eller (sol, sağ)
        };
        struct Skeleton { Pose part[static_cast<int>(BodyPart::Count)]; };

        // Yürüyüş evresini dt kadar ilerletir (speed: m/s, maxSpeed'e göre adım boyu).
        float WalkCycle(float phase, float speed, float maxSpeed, float dt);
        // Ayak bileğinin evredeki yeri: ahead gövdeye göre ön (m), lift yerden yükselme (m). stride: döngü boyu.
        void FootPath(float phase, float stride, float& ahead, float& lift);
        // İki kemikli zincir: kökten hedefe, bükülme yönü pole. Orta eklemi ve ulaşılan ucu verir. Uzak hedefte kol düz uzanır.
        void SolveLimb(const float root[3], const float target[3], float upper, float lower, const float pole[3], float middle[3], float end[3]);
        void Solve(const Input& in, Skeleton& out);
    }
}

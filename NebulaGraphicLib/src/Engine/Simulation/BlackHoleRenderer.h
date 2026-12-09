#pragma once

// Kerr (dönen) kara deliği: kütleçekimsel merceklenme + ince yığılma diski, piksel başına GPU ışın izleme.
// a = 0'da Schwarzschild çözümüne indirgenir.
//
// Her piksel için ışık yolu (boş jeodezik) pixel shader içinde sayısal olarak integre edilir; CPU yalnızca
// kamera ve sabitleri hazırlar. Birimler: G = c = M = 1, spin a = J/M ∈ (-1, 1). Dönme ekseni +y.
//
// Kaynaklar:
//  - Kerr metriği, Boyer-Lindquist koordinatları; boş jeodezikler için korunan E, L = b·E ve Carter sabiti Q = q·E²
//    (Carter 1968). Hamilton biçimindeki ışın denklemleri: James, von Tunzelmann, Franklin & Thorne 2015,
//    "Gravitational lensing by spinning black holes in astrophysics, and in the movie Interstellar",
//    Class. Quantum Grav. 32, 065001, Ek A (A.15). Türevler bu çalışmada analitik olarak alınmıştır; RK4 ile integre edilir.
//  - Kamera: sıfır açısal momentumlu gözlemci (ZAMO/FIDO), Bardeen, Press & Teukolsky 1972 (ApJ 178, 347);
//    yerel yönden (b, q, p_r, p_θ) dönüşümü: James ve ark. 2015, (A.9)-(A.11).
//  - En içteki kararlı dairesel yörünge (ISCO): Bardeen, Press & Teukolsky 1972, denklem (2.21).
//  - İnce disk akısı (sıfır tork iç sınır): Page & Thorne 1974 (ApJ 191, 499), Kerr için kapalı biçim (denklem 15n).
//  - Frekans kayması g = E_FIDO / (u^t (1 - Ω b)), dairesel ekvator yörüngesi Ω = 1 / (r^{3/2} + a):
//    Bardeen ve ark. 1972; Luminet 1979 (A&A 75, 228). Gözlenen tayf g·T sıcaklığında Planck eğrisidir (I_ν/ν³ değişmezi).
//  - Planck tayfı -> XYZ: CIE 1931 renk eşleme fonksiyonlarının analitik çok-loblu Gauss yaklaşımı
//    (Wyman, Sloan & Shirley 2013, JCGT 2(2)); XYZ -> doğrusal sRGB: IEC 61966-2-1 matrisi.
//  - Çözünürlük ölçeği: ışın izleme düşük çözünürlüklü hedefe yapılır, ekrana doğrusal (bilinear) filtreyle büyütülür.

#include "../Graphics/Renderer/Renderer.h"

#include <memory>

namespace Nebula
{
    struct BlackHoleCamera
    {
        float position[3] = { 0, 0, 30 }; // M birimi; olay ufku dışında olmalı (dönme ekseni +y)
        float right[3] = { 1, 0, 0 };
        float up[3] = { 0, 1, 0 };
        float forward[3] = { 0, 0, -1 };
        float tanHalfFov = 0.45f;
        float aspect = 16.0f / 9.0f;
    };

    struct BlackHoleSettings
    {
        float spin = 0.9f;                // a = J/M; negatif: disk kara deliğe ters yönde döner
        bool showDisk = true;
        bool diskInnerAtIsco = true;      // iç kenar = ISCO (Page-Thorne sıfır tork sınırı)
        float diskInner = 6.0f;           // diskInnerAtIsco kapalıysa (ISCO'dan küçük olamaz)
        float diskOuter = 20.0f;
        float peakTemperatureK = 6000.0f; // disk akısının en yüksek olduğu yarıçaptaki sıcaklık
        float diskBrightness = 0.5f;      // HDR çarpanı (tepe sıcaklığındaki kaymasız disk Y = 1 olur)
        bool frequencyShift = true;       // Doppler + kütleçekimsel kayma
        float starBrightness = 1.0f;
        bool checkerSky = false;          // merceklenmeyi göstermek için damalı gökyüzü
        float stepScale = 0.03f;          // RK4 adımı (yakın bölgede) = stepScale * r
        int maxSteps = 1500;
    };

    class BlackHoleRenderer
    {
    public:
        void Initialize(Renderer& renderer);
        void Shutdown();

        // Işınları kendi (ölçeklenmiş çözünürlüklü) HDR hedefine izler. Sahne pass'i başlamadan önce çağrılmalı.
        void Trace(const BlackHoleCamera& camera, const BlackHoleSettings& settings,
            uint32_t viewportWidth, uint32_t viewportHeight, float resolutionScale);
        // İzlenen görüntüyü etkin render pass'e doğrusal filtreyle büyüterek yazar.
        void Composite();

        uint32_t GetTraceWidth() const { return m_traceWidth; }
        uint32_t GetTraceHeight() const { return m_traceHeight; }

        static float HorizonRadius(float spin);
        static float IscoRadius(float spin);

    private:
        Renderer* m_renderer = nullptr;
        std::shared_ptr<Shader> m_traceShader;
        std::shared_ptr<Shader> m_upscaleShader;
        std::shared_ptr<RenderTarget> m_target;
        uint32_t m_traceWidth = 0;
        uint32_t m_traceHeight = 0;
    };
}

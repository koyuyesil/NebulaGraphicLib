#pragma once

// Yamalı konik aktarım hesapları (Curtis, "Orbital Mechanics for Engineering Students", 3. bs., böl. 8; Bate, Mueller &
// White §7.4). Bir cismin etki alanında o cismin çekimi tek başına alınır; etki alanı sınırında hız, cismin hızı eklenip
// çıkarılarak bir sonraki koniğe geçirilir. Planlama içindir: fizik (PhysicsWorld) her zaman N-cisim kütleçekimidir ve
// plan her karede aracın gerçek durumundan yeniden çözülür (kapalı döngü), böylece yamalı koniğin hatası düzeltilir.
//
// Saf matematik: sahne ya da varlık bilmez. Eksenler eylemsiz (ör. J2000 ekvatoral), birimler SI.

#include "Kepler.h"

namespace Nebula
{
    namespace PatchedConic
    {
        // r yarıçaplı dairesel yörünge ile hiperbolik fazla hızı v∞ olan hiperbol arasındaki teğetsel itki (kaçış ya da
        // yakalama; Curtis denk. 8.42 ve 8.59): Δv = √(v∞² + 2μ/r) − √(μ/r).
        double HyperbolicDv(double mu, double vinf, double r);

        // Yaklaşma hiperbolünün yakın geçiş yarıçapı rp olması için nişan uzaklığı (çarpma parametresi, B-düzlemi;
        // Curtis denk. 8.58): Δ = rp √(1 + 2μ / (rp v∞²)).
        double AimRadius(double mu, double vinf, double rp);

        // Nişan noktasının cismin merkezine göre konumu: v∞'ye dik, |out| = aim. Yön, oluşacak yörüngenin açısal momentumu
        // `normal` ile aynı yönde olacak biçimde seçilir (h = Δ × v∞ ∥ normal ⇒ Δ̂ = v̂∞ × n̂). v∞ ∥ normal ise sıfır.
        void AimOffset(const double vinf[3], const double normal[3], double aim, double out[3]);

        // Park yörüngesinden kaçış (Curtis §8.7): [earliest, earliest + window] aralığında, aracın hız yönünde yapılan
        // itkiyle çıkan hiperbolün asimptotu istenen v∞ yönüne en yakın olan an aranır (tarama + altın oran inceltmesi).
        // İtki: hız yönünde, büyüklüğü hiperbolün o yarıçaptaki hızına tamamlayan Δv (dairesel park yörüngesinde teğetsel).
        struct Escape
        {
            bool valid = false;
            double time = 0.0;        // s: park durumunun anına göre
            double dv[3] = { 0, 0, 0 };
            double angle = 0.0;       // rad: elde edilen asimptot ile istenen v∞ arasındaki açı (düzlem dışı kalan dahil)
            Kepler::State before;     // itki anındaki durum (itkiden önce)
        };
        Escape PlanEscape(double mu, const Kepler::State& park, const double vinf[3], double earliest, double window);

        // Durumdan bir sonraki yörünge tabanına (periapsis) kalan süre ve oradaki durum. Hiperbolde taban geçildiyse false.
        bool NextPeriapsis(double mu, const Kepler::State& s, double& seconds, Kepler::State& at);
    }
}

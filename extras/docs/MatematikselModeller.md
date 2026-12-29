# Matematiksel modeller ve kaynakları

Motordaki her hesaplama, uygulandığı dosya ve dayandığı kaynak. Yeni bir yöntem eklenince buraya bir satır eklenir
(CLAUDE.md). "Yaklaşık" sütunu, kullanıcı onayıyla kullanılan ve kodda "yaklaşık yöntem" diye işaretlenen hesapları
gösterir. Yollar `src/` altına göredir; `example/` ile başlayanlar depo köküne, `Scripts/`, `Scenes/`, `Assets/` oyunun klasörüne
(`example/AyGorevi`) göredir.

Sık geçen kaynakların kısaltmaları:

| Kısaltma | Kaynak |
| --- | --- |
| Curtis | H. D. Curtis, *Orbital Mechanics for Engineering Students*, 3. bs., Butterworth-Heinemann, 2014 |
| Battin | R. H. Battin, *An Introduction to the Mathematics and Methods of Astrodynamics*, rev. bs., AIAA, 1999 |
| BMW | Bate, Mueller & White, *Fundamentals of Astrodynamics*, Dover, 1971 |
| Wie | B. Wie, *Space Vehicle Dynamics and Control*, 2. bs., AIAA, 2008 |
| Meeus | J. Meeus, *Astronomical Algorithms*, 2. bs., Willmann-Bell, 1998 |
| Goldstein | Goldstein, Poole & Safko, *Classical Mechanics*, 3. bs., 2002 |
| Ericson | C. Ericson, *Real-Time Collision Detection*, Morgan Kaufmann, 2005 |
| RTR | Akenine-Möller ve ark., *Real-Time Rendering*, 4. bs., 2018 |
| Cozzi & Ring | P. Cozzi, K. Ring, *3D Engine Design for Virtual Globes*, CRC, 2011 |
| Ulrich | T. Ulrich, "Rendering Massive Terrains using Chunked Level of Detail Control", SIGGRAPH 2002 kursu |
| B&T | J. Binney, S. Tremaine, *Galactic Dynamics*, 2. bs., Princeton, 2008 |
| Gregory | J. Gregory, *Game Engine Architecture*, 3. bs., CRC, 2018 |

## Yörünge mekaniği (`Engine/Orbital`)

| Hesaplama | Dosya | Kaynak | Yaklaşık |
| --- | --- | --- | --- |
| Stumpff fonksiyonları C(z), S(z), z≈0 seri açılımı | `Engine/Orbital/Kepler.h/.cpp` | Curtis denk. 3.52–3.53 | |
| Evrensel Kepler denklemi, Newton yinelemesi (hiperbolde başlangıç χ₀ = √(−a)(F − F₀), hiperbolik Kepler denkleminden) | `Engine/Orbital/Kepler.cpp` | Curtis §3.7, denk. 3.46, Alg. 3.3; §3.5 denk. 3.40, 3.44, 3.57 | |
| Lagrange f, g katsayıları ile durum ilerletme | `Engine/Orbital/Kepler.cpp` | Curtis denk. 3.69, Alg. 3.4 | |
| Kepler denklemi M = E − e sin E | `Engine/Orbital/Kepler.h`, `Engine/Physics/Ephemeris.cpp` | Curtis Alg. 3.1 | |
| Yeriberi/yeröte, dışmerkezlik (r_p = h²/μ(1+e)) | `Engine/Orbital/Kepler.h` | Curtis §2.6 | |
| Yörünge öğelerinden durum (perifokal → referans, R3 R1 R3) | `Engine/Orbital/Kepler.cpp` | Curtis §4.6, denk. 4.49 | |
| Durumdan yörünge öğeleri (a, e, i, …) | `Engine/Orbital/RelativeMotion.cpp`, `Engine/Vehicle/PilotAssist.cpp` | Curtis Alg. 4.2 | |
| J2 (basıklık) ivmesi a = −(3/2) J2 μ R²/r⁵ [(1 − 5 (r̂·p̂)²) r + 2 (r·p̂) p̂]; Dünya J2 = 1,0826359·10⁻³, R = 6378136,6 m | `Engine/Physics/Oblateness.h`, `Engine/Physics/PhysicsWorld.cpp`, `Engine/Orbital/NBodyPropagator.cpp` | Montenbruck & Gill, *Satellite Orbits*, §3.2; değerler IERS Conventions (2010) Tablo 1.1 | J3 ve üstü yok. Ölçülen (`j2`): ISS düğüm kayması −4,952°/gün, birinci derece formül −4,948°/gün (fark %0,07) |
| Güdümde J2'li yol öngörüsü: giriş arayüzündeki açı ve karşı apsis yüksekliği sayısal yayılımla (Kepler koniği yerine) | `Engine/Vehicle/OblatePrediction.h/.cpp`, `EntryTargeting.cpp`, `ApsisManeuver.cpp` | Montenbruck & Gill §3.2; Hairer, Nørsett & Wanner §II.4 | üçüncü cisimler öngörüde yok |
| Düğümün uzun süreli kayması Ω̇ = −(3/2) n J2 (R/p)² cos i (yalnız sınama) | `Engine/Physics/Oblateness.h` | Curtis §10.6 | birinci derece |
| Kinematik uydunun çizelgeli yörüngesi: aynı kuvvet modeliyle yayılım, 30 s aralıklı düğümlerde beşinci derece Hermite ara değer | `Engine/Orbital/SatelliteEphemeris.h/.cpp` | Hairer, Nørsett & Wanner §II.6 | |
| Yüksek duyarlıklı efemeris: JPL DE440 kesiti (1968–2040), Chebyshev açılımı, Clenshaw yinelemesi; UTC → TDB artık saniyelerle | `Engine/Physics/EphemerisKernel.h/.cpp`, `example/AyGorevi/Tools/build_ephemeris.py` | Park ve ark. 2021, AJ 161, 105; NAIF *SPK Required Reading* tip 2; IERS Bulletin C | TDB − TT (≤ 2 ms) ihmal. Ölçülen (`ephemeris`): Horizons'tan Ay ≤ 3,2 m, gezegenler ≤ 1 m; düşük duyarlıklı formüllerde Ay 1 143 km'ye dek |
| Kuvvet modelinin gerçek uçuşla karşılaştırması (Artemis II, itkisiz yaylar; yalnız sınama) | `tests/FlownArcTests.cpp` | NAIF Artemis II SPK rev. F; hız: Fornberg 1988 merkezi farkları | Ölçülen (`flown`): 24 saatte 4,5–14 km; Ay geçişi içinde 43 saatte 20 km. Kalan ~2–5 µm/s², büyük olasılıkla araç kaynaklı itme (modelde yok) |
| Lambert problemi (evrensel değişkenler, tek tur) | `Engine/Orbital/Lambert.h/.cpp` | Curtis §5.3, Alg. 5.2, denk. 5.35 | |
| Oskülatör konik örnekleme (yörünge çizgisi) r(ν) = p/(1+e cos ν) | `Engine/Orbital/OrbitPath.h/.cpp` | Curtis §2.6 denk. 2.45, §4.4 | |
| LVLH çerçevesi (R-bar, V-bar, H-bar) | `Engine/Orbital/RelativeMotion.h/.cpp` | Curtis §7.2 | |
| Clohessy–Wiltshire durum geçiş matrisi | `Engine/Orbital/RelativeMotion.cpp` | Curtis §7.4–7.5, denk. 7.36, 7.53 | yaklaşık (doğrusallaştırma, dairesel hedef) |
| CW iki itkili hedefleme | `Engine/Orbital/RelativeMotion.cpp` | Curtis §7.5, denk. 7.56 | |
| CW ikinci derece hata sınırı ½·3n²(\|δr\|²/r)t² + \|δr\|²/(2r) | test (`test_cw`) | Curtis §7.4 (doğrusallaştırmanın kalan terimi) | |
| Düzlem değişimi Δv = 2v sin(Δi/2) | `Engine/Orbital/RelativeMotion.h` | Curtis denk. 6.21 | |
| Sinodik süre ve faz açısı değişimi | `Engine/Orbital/RelativeMotion.cpp` | Curtis §6.10 | |
| Kepler yörüngesi bileşeni (ray üzerinde cisim) | `Engine/Scene/Scene.h` | Curtis §2.6–2.10, Alg. 4.2 | |

## Gök mekaniği ve çerçeveler (`Engine/Physics`, `Engine/Math`)

| Hesaplama | Dosya | Kaynak | Yaklaşık |
| --- | --- | --- | --- |
| Gezegen konumları (Kepler öğeleri, 1800–2050) | `Engine/Physics/Ephemeris.h/.cpp` | E. M. Standish (JPL), "Keplerian Elements for Approximate Positions of the Major Planets", Tablo 1 | düşük duyarlıklı efemeris |
| Ay konumu, presesyon | `Engine/Physics/Ephemeris.h/.cpp` | Meeus böl. 21 ve 47 | düşük duyarlıklı |
| Kütleçekim parametreleri GM | `Engine/Physics/Ephemeris.h` | JPL DE440 (Park ve ark. 2021, AJ 161, 105) | |
| Dönme modelleri (kutup α0, δ0, asal meridyen W) | `Engine/Physics/Ephemeris.h/.cpp` | IAU WGCCRE 2009 (Archinal ve ark. 2011, CMDA 109, 101) | |
| Astronomik birim | `Engine/Physics/Ephemeris.h` | IAU 2012 B2 | |
| Gövde sabit çerçeve, yerel ufuk sistemi | `Engine/Math/CelestialMath.h` | Meeus §13; IAU WGCCRE | |
| Dönen çerçevede eylemsizlik ivmeleri a_rel = a − ω̇×r − 2ω×v − ω×(ω×r) | `Engine/Physics/PhysicsWorld.cpp`, `Engine/Physics/CelestialFrame.h` | Goldstein §4.10 | |
| Serbest düşen çerçevede gelgit (üçüncü cisim) ivmesi | `Engine/Scene/Scene.h`, `Engine/Physics/PhysicsWorld.cpp` | Curtis §10.10; Montenbruck & Gill, *Satellite Orbits* §3.2 | |
| Etki alanı (SOI, Laplace yarıçapı): baskın çekici seçimi | `Engine/Physics/CelestialFrame.h` | Curtis §8.5; BMW §7.4 | gösterim ve planlama için |
| Zaman hızlandırma, ray kademesi: tek çekicide kesin Kepler; birden çok çekici ya da J2'de uyarlamalı adımlı N-cisim (Dormand–Prince 5(4)) | `Engine/Physics/TimeWarp.h/.cpp`, `Engine/Orbital/NBodyPropagator.cpp` | Curtis §3.7; Hairer, Nørsett & Wanner §II.4–II.5 | araçların birbirini çekmesi yok. Ölçülen (`j2`): 420 km yörüngede 24 saat sonra 1× fizikten (h = 0,1 s) fark 1000×'te 2,7 m, 100 000×'te 2,1 m |
| Dönen çerçevede iz kayması Δλ = −ωT | `Engine/Scene/Scene.cpp` | Goldstein §4.10 (döner çerçeve kinematiği) | |
| Newton kütleçekim sabiti G | `Engine/Scene/Scene.h` | CODATA 2018 (Tiesinga ve ark. 2021) | |
| Standart yerçekimi g_n | `Engine/Scene/Scene.h` | 3. CGPM, 1901 | |

## Fizik motoru (`Engine/Physics`)

| Hesaplama | Dosya | Kaynak | Yaklaşık |
| --- | --- | --- | --- |
| Sabit adımlı benzetim, biriktirici | `Engine/Physics/PhysicsWorld.h` | G. Fiedler, "Fix Your Timestep!", 2004 | |
| Hız-Verlet integratörü (simplektik) | `Engine/Physics/PhysicsWorld.cpp`, `Engine/Physics/NBodyGravity.h` | Verlet 1967; Swope ve ark. 1982; Hairer, Lubich & Wanner 2003 | |
| Hıza bağlı kuvvette örtük Verlet | `Engine/Physics/PhysicsWorld.cpp` | Spreiter & Walter 1999, J. Comput. Phys. 152 | |
| N-cisim doğrudan toplama | `Engine/Physics/NBodyGravity.h` | Newton, *Principia* III; Aarseth 2003 §1.2 | |
| Toplu rota yayılımı (kısıtlı N-cisim) | `Engine/Physics/NBodyGravity.h` | Curtis §2.12 | |
| Olay güdümlü çarpışma, kesin temas zamanı | `Engine/Physics/PhysicsWorld.h/.cpp` | Alder & Wainwright 1959; Rapaport böl. 14; Press ve ark., *Numerical Recipes* §9.1, §9.5 | |
| Çarpışma enerji kaybı ΔK = ½μ(1−e²)v_n² | `Engine/Physics/PhysicsWorld.h` | Goldsmith, *Impact*, 1960 | |
| Temas kuvvetleri, Signorini LCP | `Engine/Physics/PhysicsWorld.cpp` | Baraff 1994 | |
| Kısıt kayması düzeltmesi | `Engine/Physics/PhysicsWorld.cpp` | Cline & Pai 2003; Ascher ve ark. 1995 | |
| Korunumlu ilerleme (uzaklık alanı) | `Engine/Physics/PhysicsWorld.h` | Mirtich 1996 (tez §2.3) | |
| Oyun modu ardışık itki çözücüsü | `Engine/Physics/PhysicsWorld.cpp`, `Engine/Scene/Scene.h` | Catto 2006, GDC; Box2D | yaklaşık (oyun modu) |
| Işın–küre, ışın–düzlem, küre–AABB, nokta–doğru parçası | `Engine/Physics/PhysicsWorld.cpp`, `Engine/Gameplay/GameplaySystem.cpp`, `Engine/Scene/Scene.cpp` | Ericson §5.3.2, §5.3.1, §5.2.5, §5.1.2 | |
| Krater şekli oranları | `Engine/Physics/CraterTerrain.h` | Pike 1977, Proc. Lunar Sci. Conf. 8 | |
| Fırlatılmış örtü kalınlığı ∝ x⁻³ | `Engine/Physics/CraterTerrain.h` | McGetchin, Settle & Head 1973, EPSL 20 | |
| Yüzeye en yakın nokta (Newton) | `Engine/Physics/CraterTerrain.h/.cpp` | Nocedal & Wright, *Numerical Optimization* §3.3, §10.3 | |
| Yüzeye ışın (küre izleme) | `Engine/Physics/CraterTerrain.h` | Hart 1996, The Visual Computer 12 | |
| Tesviye bölgesi: C¹ kübik Hermite (smoothstep) geçiş | `Engine/Physics/CraterTerrain.h/.cpp` | Ebert, Musgrave, Peachey, Perlin & Worley, *Texturing and Modeling* (3. bs.) §2 | |
| Yükseklik haritası bikübik örnekleme | `Engine/Physics/ReliefMap.h` | Catmull & Rom 1974; Keys 1981 | |
| Bölgesel ince yükseklik haritası: r = r_k + w (r_b − r_k), w = s(t_φ) s(t_λ), s(t) = 3t² − 2t³; kenarda C¹ geçiş | `Engine/Physics/ReliefMap.cpp` (`ReliefPatch`) | Hermite yumuşak adımı (*Real-Time Rendering* 4. bs.); veri: LRO LOLA LDEM 118 m, Smith ve ark. 2010, GRL 37, L18204 | |
| Çokyüzlü kütle, ağırlık merkezi, eylemsizlik | `Engine/Geometry/MeshProcessing.cpp`, `Engine/Scene/PhysicsMaterialSystem.h` | Mirtich 1996; Eberly 2002 | |
| GPU yolunda 1/√x (fp64 Newton–Raphson) | `Engine/Simulation/GpuGravity.h/.cpp` | Muller ve ark., *Handbook of Floating-Point Arithmetic* §5.3 | |

## Araç, güdüm ve denetim (`Engine/Vehicle`)

| Hesaplama | Dosya | Kaynak | Yaklaşık |
| --- | --- | --- | --- |
| Öz-eksen yönelim denetimi, hız sınırlı | `Engine/Vehicle/PilotAssist.h/.cpp` | Wie §7.3; Wie, Weiss & Arapostathis 1989, JGCD 12(3) | |
| İki itkili transfer planı (Lambert ızgarası) | `Engine/Vehicle/PilotAssist.h/.cpp` | Curtis §5.3 | |
| Lambert güdümü, kazanılacak hız v_g | `Engine/Vehicle/PilotAssist.h`, `Engine/Vehicle/RendezvousGuidance.h` | Battin §14 (§14.6) | |
| Bekleme noktasına CW aktarımı | `Engine/Vehicle/RendezvousGuidance.h/.cpp` | Curtis §7.5, denk. 7.56 | |
| Kayma eğimi ρ̇ = aρ + ρ̇_T | `Engine/Vehicle/RendezvousGuidance.h/.cpp` | Hablani, Tapper & Dana-Bashian 2002, JGCD 25(4) §III | |
| Euler açıları M = Rz(γ)Ry(β)Rx(α) | `Engine/Scene/Scene.h`, `Runtime/UI/PilotHud.cpp` | Diebel 2006, "Representing Attitude" | |
| RCS darbe modülasyonu (PWPF): τḟ = K(u − y) − f, Schmitt tetiği U_on/U_off; doluluk T_on/(T_on+T_off), en kısa darbe −τ ln(1 − h/K) | `Engine/Vehicle/Pwpf.h/.cpp` | Wie, *Space Vehicle Dynamics and Control* 2. bs. §7.3; Song & Agrawal 2001, JGCD 24(1) | |
| Araç dönmesi: I ω̇ = τ − ω × (I ω) asal eksenlerde, kuaterniyon üstel güncelleme; türdeş silindir eylemsizliği | `Engine/Vehicle/VehicleDynamics.h/.cpp` | Wie §5.1; Shepperd 1978 (matris → kuaterniyon), JGC 1(3) | |
| Ardışık katlar: ṁ = F/(Isp g0), Δv = Σ Isp g0 ln(m0/m1) | `Engine/Vehicle/VehicleDynamics.h/.cpp` | Sutton & Biblarz, *Rocket Propulsion Elements* 9. bs., §2.3, §4.7 | |
| Otonom yaklaşmada öteleme komutu: u = Rᵀ v_g · m / (τ T_rcs), τ = 1 s, [−1,1]’e kırpılır (oransal hız-kazanım yasası); araç dinamiği her sabit fizik adımında h ile ilerler (zaman hızlandırmada da) | `Engine/Vehicle/VehicleController.h/.cpp` | Battin, *An Introduction to the Mathematics and Methods of Astrodynamics* §9.4 (velocity-to-be-gained); Hablani 2002 | |
| Kenetlenme teması: kapı eksenleri arası eksenel boşluk, yanal kayma, eksen açısı ve kapanma hızı yakalama zarfıyla karşılaştırılır; zarf içinde tam esnek olmayan çarpışma v = (m₁v₁ + m₂v₂)/(m₁ + m₂), dışında Newton çarpma yasası j = −(1+e) v_n / (1/m₁ + 1/m₂), e = 0,5 | `Engine/Vehicle/VehicleController.cpp` | NASA IDSS (International Docking System Standard) Rev. E §3.2; Goldstein, *Classical Mechanics* §1.2; Baraff 1997 (SIGGRAPH ders notları, çarpma) | Zarf IDSS'den gevşek |
| Kenetli yığın: eylemsizlik yığın kütle merkezine göre paralel eksen teoremi I = I₁ + m₁(|d₁|²𝟙 − d₁d₁ᵀ) + I₂ + m₂(…) (köşegen, kapılar eksen üzerinde iken tam); bağlı araç taşıyıcının gövde çerçevesinde sabit | `Engine/Vehicle/VehicleController.cpp` | Goldstein §5.3 | Öteleme referansı taşıyıcının merkezi (yığın KM kayması ihmal) |
| LVLH yönelim tutma: R_ref = L(t)·B, L = [r̂, ĥ×r̂, ĥ], ω_LVLH = (r × v)/|r|²; kare içinde Rodrigues ile döndürülür, AttitudeControl (Wie §7.3) + PWPF | `Engine/Vehicle/VehicleController.cpp` | Wie, *Space Vehicle Dynamics and Control* §7.3; Fehse, *Automated Rendezvous and Docking of Spacecraft* §3.1 (LVLH) | |
| Denetim kaynağı birleştirme (insan eksen başına öncelikli) | `Engine/Control/ControlChannel.h/.cpp` | — (mimari kural, Aşama 5) | |
| SAS yönelim tutma: hata dönme vektörü φ = log(Rᵀ R_ref), yakalama |ω| < 0,02 rad/s; yön modlarında R_ref en kısa dönmeyle (Rodrigues) çevrilir | `Engine/Vehicle/PilotAssist.cpp` (AttitudeCommand) | Wie §7.3 (faz düzlemi, sınır döngüsü); Markley & Crassidis 2014 §2.9 | |
| Süzülüş yönelimi (Coast) ve faz düzlemi ölü bandı: kuyruk (−Y) Güneş'e (ephemeris Güneş yönü), yuvarlanma serbest (Rodrigues ile en kısa dönme); eksen başına ±δ (Orion: yunuslama 2°, yuvarlanma 6°, sapma 4°), bant içinde |ω| < 0,01°/s (yakın değer, yayımlanmamış) ise itici ateşlenmez, bant dışında yalnız |φ| − δ düzeltilir; manevra hızı 0,5°/s | `Engine/Vehicle/PilotAssist.cpp` (AttitudeControl, ReferenceDirection), `VehicleSpec::coastSunTail/holdDeadband` | Richardson vd., *Artemis I Orion Orbit Control System Performance* (AAS 2024; faz düzlemi, kuyruk Güneş'e, ölü bantlar, 0,5°/s); Wie §7.3 | |
| Apsis geometrisi ve kalan süre: e⃗ = ((v² − μ/r) r⃗ − (r⃗·v⃗) v⃗)/μ, a = 1/(2/r − v²/μ); elipste E = 2 atan(√((1−e)/(1+e)) tan(ν/2)), M = E − e sin E, t_Pe = (2π − M)/n, t_Ap = (3π − M)/n (mod 2π/n); hiperbolde tanh(F/2) = √((e−1)/(e+1)) tan(ν/2), t_Pe = −(e sinh F − F)/n | `Engine/Vehicle/PilotAssist.cpp` (OrbitSummary) | Curtis, *Orbital Mechanics for Engineering Students* §2.5, §3.4–3.5 | |
| Üstten yörünge panosu: perifokal eksenler (x̂ = ê, ŷ = ĥ × x̂), r(ν) = p/(1 + e cos ν); normal görünümde Pe/Ap işareti, cismin arkasında kalınca soluk (göz–nokta parçası ile küre kesişimi) | `Runtime/UI/PilotHud.cpp` (gaugeOrbitTop, apsis) | Curtis §2.10; Real-Time Rendering 4. bs. §22.6 (ışın–küre) | |
| PFD düzeni: ADI küresi, dönme hızı ve yönelim hatası dereceli çubukları (üst yatış, sağ yunuslama, alt sapma), macenta hata iğnesi, hız ve irtifa bantları, AUTO/MANUAL, eksenel ivme 10 g / 12 g sınırları; hata φ = log(Rᵀ R_ref) | `Runtime/UI/PilotHud.cpp` (gaugeAttitude), `PilotAssist::AttitudeError` | AIAA 2010-8062 (Orion Entry Display Feeder, Şekil 2, Tablo 1); NTRS 20110013203 (Orion Capsule Handling Qualities, ekranlar) | |
| Kokpit DU3 sistemleri: kalan Δv (Tsiolkovsky, Δv = Isp g₀ ln(m₀/(m₀ − m_yakıt))); gölge silindir modeli (r⃗·ŝ < 0 ve \|r⃗ − (r⃗·ŝ)ŝ\| < R ise gölgede); kuyruk–Güneş açısı acos(−ŝ_gövde·ŷ), sınır 20° | `Runtime/UI/PilotHud.cpp` (gaugeSystems) | Curtis §6.2 (roket denklemi); Vallado, *Fundamentals of Astrodynamics and Applications* 4. bs. Alg. 34 (SHADOW, silindirik); NASA Artemis I FD14 blogu | |
| Eyleyici denetim dağıtımı: satırları eksen kapasitesine bölünmüş B̃x ≈ v, x ≥ 0 (etkin küme, NNLS); doymada yön korunarak ölçekleme; eksen kapasitesi saf eksen bileşimlerinden | `Engine/Physics/Actuators.h/.cpp` (Thrusters ve VehicleDynamics kullanır) | Lawson & Hanson 1974, *Solving Least Squares Problems* böl. 23; Bodson 2002, JGCD 25(4); Durham 1993, JGCD 16(4) | araç RCS'inin fiziği ve alevleri |
| Yörünge çizgisi (tek model, elips/hiperbol): düzleme sabit açı ızgarası θ = 2πk/N, r(θ) = p/(1 + e·û), sehim ≤ 4·10⁻⁴ × kameraya uzaklık olana dek ikiye bölme (köşeler yörüngede sabit, titremez) | `Engine/Orbital/OrbitPath.h/.cpp` (AdaptiveConic) | Curtis §2.6 (denk. 2.45); uyarlamalı alt bölme: Akenine-Möller vd., *Real-Time Rendering* 4. bs. §17.2 | — |
| Hedef yörünge tüneli ve harita "sen" etiketi: baskın çekici (konumu içeren en küçük etki alanı, yamalı konik) | `Engine/Vehicle/PilotAssist.cpp`, `Runtime/UI/CelestialHud.cpp` | Curtis, *Orbital Mechanics for Engineering Students* §8.2 (etki alanı) | — |
| Başlangıç yönelimi yerel yatay çerçevede (LVLH): burun hızın yataya izdüşümü, −Z yerel düşey | `example/AyGorevi/Tools/SceneBuilder/MissionScenes.cpp` | Wertz, *Spacecraft Attitude Determination and Control* §2.2 | — |
| Kokpit kamerası: gövde → dünya dönmesi, baş dönüşü (eksen–açı, Rodrigues) | `Runtime/Scene/SceneRuntime.cpp`, `Runtime/Camera/OrbitCamera.h` | Diebel 2006 §5; Goldstein §4.8 (Rodrigues dönme formülü) | |

## Çizim (`Engine/Graphics`, `Runtime/Rendering`)

| Hesaplama | Dosya | Kaynak | Yaklaşık |
| --- | --- | --- | --- |
| Cook–Torrance aynasal BRDF | `Engine/Graphics/Pbr/PbrShaders.h` | Cook & Torrance 1982 | |
| GGX dağılımı, α = pürüzlülük² | `Engine/Graphics/Pbr/PbrShaders.h` | Walter ve ark. 2007; Burley 2012 | |
| Yükseklik bağıntılı Smith görünürlüğü | `Engine/Graphics/Pbr/PbrShaders.h` | Heitz 2014 | |
| Schlick Fresnel | `Engine/Graphics/Pbr/PbrShaders.h` | Schlick 1994; glTF 2.0 Ek B | |
| Metal-pürüzlülük malzemesi | `Engine/Assets/SurfaceMaterial.h` | Khronos glTF 2.0 §3.9 | |
| Metal F0 değerleri | `Engine/Assets/PhysicalMaterial.h` | RTR Tablo 9.2 | |
| Nokta ışık zayıflaması | `Engine/Graphics/Pbr/PbrShaders.h` | Karis 2013 | |
| Ortam aynasal BRDF | `Engine/Graphics/Pbr/PbrShaders.h` | Karis 2014 | yaklaşık (analitik uydurma) |
| Yarıküre ortam ışığı | `Engine/Graphics/Pbr/PbrShaders.h` | RTR §10.3 | |
| Gölge haritası + PCF | `Engine/Graphics/Pbr/PbrShaders.h` | Williams 1978; Reeves ve ark. 1987; RTR §7.5 | |
| Gölge texel sabitleme, normal ofseti | `Engine/Graphics/Pbr/PbrRenderer.cpp` | RTR §7.4.2; Holbert 2011 | |
| Türevlerden kotanjant çerçevesi | `Engine/Graphics/Pbr/PbrShaders.h` | Schüler 2006, ShaderX5 | |
| Üç düzlemli izdüşüm, whiteout karışımı | `Engine/Graphics/Pbr/PbrShaders.h` | Geiss, GPU Gems 3 böl. 1; Golus 2017 | |
| Normal dağılımı süzme (vMF / Toksvig) | `Engine/Graphics/Pbr/PbrShaders.h` | Han ve ark. 2007; Neubelt & Pettineo 2013; RTR §9.13.1 | |
| Üstel sis | `Engine/Graphics/Pbr/PbrShaders.h` | RTR §14.4 | |
| Normal matrisi | `Engine/Graphics/Pbr/PbrRenderer.cpp` | RTR §4.1.7 | |
| Köşe normalleri (açı ağırlıklı) | `Engine/Geometry/MeshProcessing.h`, `Engine/Graphics/Mesh/LitMesh.h` | Thürmer & Wüthrich 1998; RTR §16.3 | |
| Mip ve yönsüz süzgeç | `Engine/Graphics/RenderCore/Resources.h` | RTR §6.2.2 | |
| Kameraya göreli çizim (RTE) | `Engine/Math/Vector.h`, `Runtime/Camera/OrbitCamera.h`, `Runtime/Rendering/ViewerRendering.h` | Cozzi & Ring §5.4 | |
| Göreli merkez (RTC) | `Runtime/Rendering/PlanetRenderer.h` | Cozzi & Ring §5.3 | |
| Çoklu izdüşüm hacmi | `Engine/Graphics/Pbr/PbrRenderer.h/.cpp`, `Runtime/Rendering/PbrSceneRenderer.cpp` | Cozzi & Ring §6.4 | |
| Öbekli LOD, etekler, geomorph | `Runtime/Rendering/PlanetRenderer.h/.cpp`, `Engine/Graphics/Pbr/PbrShaders.h` | Ulrich §4–5; Cozzi & Ring böl. 12–14 | |
| Görüş hacmi düzlemleri | `Runtime/Rendering/PlanetRenderer.h` | Gribb & Hartmann 2001 | |
| Sınır küresi–görüş hacmi elemesi (yan düzlemler; derinlik kesit başına) | `Engine/Graphics/Pbr/PbrRenderer.cpp` (OutsideFrustumSides) | Gribb & Hartmann 2001; Real-Time Rendering 4. bs. §19.4 | `rendercost` |
| Ufuk ayıklaması | `Runtime/Rendering/PlanetRenderer.cpp` | Cozzi & Ring §12.4.3; Ring 2013 | |
| Geometrik ufuk çemberi: merkez C + (R²/d²)(E−C), ρ = R√(1−R²/d²) | `Runtime/UI/CelestialHud.cpp` | Cozzi & Ring §12.4.3 (ufuk konisi) | |
| Rota tüneli: dönmesi en az çerçeve (çift yansıma) | `Engine/Orbital/RouteTube.h/.cpp` | Bishop 1975, Amer. Math. Monthly 82(3); Wang, Jüttler, Zheng & Liu 2008, ACM TOG 27(1), Alg. 1 | |
| Tünel sapması: noktanın çoklu çizgiye izdüşümü | `Engine/Orbital/RouteTube.cpp` | Ericson §5.1.2 | |
| Yörünge tüneli: elipse en yakın nokta, f(E) = (r(E) − q)·r′(E) = 0 için Newton | `Engine/Orbital/OrbitTunnel.cpp` | Eberly 2013, *Distance from a Point to an Ellipse* (Geometric Tools); Curtis §2.9, §3.4 | |
| Yörünge tüneli çerçevesi: düzlemsel eğride dönmesi en az çerçeve = (n = t × W, W) | `Engine/Orbital/OrbitTunnel.cpp` | Bishop 1975, Amer. Math. Monthly 82(3) (düzlemsel eğride burulma sıfır) | |
| Kameraya uyarlanmış eğri örnekleme: sehim s²/(8ρ) ≤ ε·d, d parçanın kameraya en yakın uzaklığı | `Engine/Orbital/OrbitTunnel.cpp`, yörünge çizgileri `Runtime/Rendering/SceneView.cpp` | Akenine-Möller ve ark., *Real-Time Rendering* 4. bas., §17.7 (ekran uzayı hatası); çember sehimi s²/(8ρ) | |
| Sınırlı giriş manevrası: Lambert ızgarası + araç sınırları (Δv ≤ bütçe − min(%10, 50 m/s), itki ≤ uçuşun %10'u, dönme süresi θ/ω) | `Engine/Vehicle/PilotAssist.cpp` (`MakePlan`) | Curtis §5.3 (Lambert), §6.2 (anlık itki varsayımı); Wie §7.3 (hız sınırlı dönüş) | |
| Yamalı konikler: etki alanı geçişinde koniden koniye (Ay'a gidiş, Ay'dan dönüş planları) | `Engine/Orbital/PatchedConic.h/.cpp`, `Engine/Vehicle/PilotAssistTransfer.cpp` | Curtis böl. 8 (§8.5–8.9), §9.5–9.7; Bate, Mueller & White §7.4 | |
| Kaçış/yakalama Δv: √(v∞² + 2μ/r) − √(μ/r) | `Engine/Orbital/PatchedConic.cpp` (`HyperbolicDv`) | Curtis denk. 8.42, 8.59 | |
| B-düzlemi nişanı: Δ = rp √(1 + 2μ/(rp v∞²)), Δ̂ = v̂∞ × n̂ | `Engine/Orbital/PatchedConic.cpp` (`AimRadius`, `AimOffset`) | Curtis denk. 8.58 | |
| Kaçış itkisi anı: hiperbol asimptotu θ∞ = arccos(−1/e), e = 1 + r v∞²/μ (tarama + altın oran) | `Engine/Orbital/PatchedConic.cpp` (`PlanEscape`) | Curtis denk. 2.97, §8.7; Press ve ark., *Numerical Recipes* §10.2 | |
| Bir sonraki taban: süre Kepler denkleminden (eliptik M = E − e sin E, hiperbolik M = e sinh F − F); taban durumu öğelerden (r_p = h²/(μ(1+e)) ê, v_p = \|h\|/r_p ĥ × ê) | `Engine/Orbital/PatchedConic.cpp` (`NextPeriapsis`) | Curtis §2.8, §3.4, §3.5 | |
| Yakalama: tabana Lambert düzeltmesi + daire yörüngeye kazanılacak hız v_c (ĥ × r̂) − v | `Engine/Vehicle/PilotAssistTransfer.cpp` | Curtis §6.2; Battin §14 | |
| Uzun varış itkisinin ortalanması (sabit ivmede göreli konum hatası birinci mertebede sıfır) | `Engine/Vehicle/PilotAssist.cpp` (`UpdatePlan`) | Curtis §6.2 (anlık itki varsayımı) | |
| Aktarım itkisinin bölünmesi (uzun itkide yerçekimi kaybı: önce yeröte yükseltme, kalan bir sonraki yerberide) | `Engine/Vehicle/PilotAssistTransfer.cpp` (`raise`) | Robbins 1966, "An analytical study of the impulsive approximation", AIAA J. 4(8); Curtis §6.2 | |
| Yanaşmada hedefin dairesel yörüngesine giriş: kazanılacak hız v_c (n̂ × r̂) − v | `Engine/Vehicle/PilotAssist.cpp` (`UpdatePlan`, Approach) | Battin §14 | |
| Plan yolu çizimi: eylemsiz konik, merkez cismin şu anki konum ve yönelimiyle (yamalı konik gösterimi) | `Engine/Vehicle/PilotAssist.cpp`, `PilotAssistTransfer.cpp` | Curtis §8.5 | |
| Dönen cisim arazisi: sorgu yönü önce yerel eksene (Rᵀu), eğim geri (R g) | `Engine/Physics/CraterTerrain.cpp` (`SetOrientation`), `Runtime/Rendering/PlanetRenderer.cpp` | dik dönüşüm; Real-Time Rendering 4. bs. §4.1 | |
| Dünya yüzeyi: WGS 84 elipsoidi r = ab/√((b cos ψ)² + (a sin ψ)²) + kara yüksekliği; jeodezik → jeosantrik enlem tan φ = tan ψ/(1 − f)² | `example/AyGorevi/Tools/prepare_earth_maps.py`, `Assets/Earth` | NIMA TR8350.2 (WGS 84); Torge & Müller, *Geodesy* §6.2.1; NASA Blue Marble NG, GEBCO | yaklaşık (geoit farkı ±100 m eklenmez) |
| Tünel geçiş puanı: Σ dt·(1 − (d/w)²) (içerideyken) | `Engine/Vehicle/PilotAssist.cpp` (`UpdateTunnelsAndScore`) | ikinci dereceden takip maliyeti; Bryson & Ho 1975, *Applied Optimal Control* §5 | eğitim ödülü |
| Akışlı iz sadeleştirme (eğrilik uyarlamalı) | `Engine/Scene/Scene.h/.cpp` | Opheim 1982; Reumann & Witkam 1974 | |
| Bloom (13 dokunuş aşağı, çadır yukarı, Karis ortalaması) | `Engine/Graphics/PostProcess/PostProcessChain.h/.cpp` | Jimenez 2014, SIGGRAPH | |
| ACES ton eşleme | `Engine/Graphics/PostProcess/PostProcessChain.cpp` | Narkowicz 2015 | yaklaşık (uydurma eğri) |
| Reinhard ton eşleme | `Engine/Graphics/PostProcess/PostProcessChain.cpp` | Reinhard ve ark. 2002, denk. 3 | |
| Atmosfer tek saçılma (Rayleigh + Mie, havadan perspektif, gökyüzü) | `Engine/Graphics/Pbr/AtmosphereShaders.h`, `PbrShaders.h` | Nishita ve ark. 1993; O'Neil 2005, GPU Gems 2 böl. 16 | |
| Gökyüzünün tek geçişte bileşimi: C = L_in + C_hedef · T (kanal başına T, çift kaynaklı karışım) | `Engine/Graphics/Pbr/PbrRenderer.cpp` (DrawScene), `AtmosphereShaders.h` | D3D11 *Dual-Source Color Blending*; OpenGL ARB_blend_func_extended (3.3 çekirdeği) | iki geçişli sonuçla aynı |
| Rayleigh ve Cornette–Shanks faz işlevleri | `Engine/Graphics/Pbr/AtmosphereShaders.h` | Rayleigh 1871; Cornette & Shanks 1992 | |
| Dünya atmosfer katsayıları (βR, βM, H_R, H_M, g) | `Engine/Scene/Scene.h` (AtmosphereComponent) | Bruneton 2017 başvuru uygulaması; Hillaire 2020 | |
| Güneş geçirgenliği tablosu T(r, μ) | `Engine/Graphics/Pbr/PbrRenderer.cpp` (ComputeTransmittanceTable), `AtmosphereShaders.h` | Bruneton & Neyret 2008; Bruneton 2017 eşlemesi | yaklaşık (onaylı): elipsoit, yüksekliği korunarak ekvator yarıçaplı küreye taşınır |
| Gezegen gölgesi: güneş ışını yere çarpar ⇔ μ < 0 ve r²μ² ≥ r² − R² | `Engine/Graphics/Pbr/AtmosphereShaders.h` (AtmoSunTransmittance) | Bruneton 2017, RayIntersectsGround | |
| Otomatik pozlama: log ışıklılık histogramı, log-ortalama L̄, E = a/L̄ | `Engine/Graphics/PostProcess/PostProcessChain.cpp` | Reinhard ve ark. 2002, denk. 1–2; RTR 4. bs. §8.2.1 | |
| Göz uyumu (üstel, aydınlanma/kararma zaman sabitleri ayrı) | `Engine/Graphics/PostProcess/PostProcessChain.cpp` | Krawczyk, Myszkowski & Seidel 2005 | |
| Ön pozlama (ışık veren çizimler E ile çarpar; HDR hedefte aralık korunur) | `Engine/Graphics/Pbr/PbrShaders.h`, `StarField.cpp`, `AtmosphereShaders.h` | Lagarde & de Rousiers 2014, "Moving Frostbite to PBR" §5.1 | |
| Dünya gece ışıkları: ışınım L = 2·10⁻³ W/(m²·sr) × doku değeri; motor birimi L·I☉/1361 | `example/AyGorevi/Tools/prepare_earth_maps.py`, `example/AyGorevi/Tools/SceneBuilder/MissionScenes.cpp` | NASA Black Marble 2016 (Román ve ark. 2018); Elvidge ve ark. 2017 (VIIRS DNB); Kopp & Lean 2011 | yaklaşık: renkli JPEG'den taban katman çıkarılarak (R₀ = sRGB 48) doğrusal ölçek |
| Havadan perspektif ve gökyüzü tablosu: Rayleigh/Mie toplamları ve optik derinlik (yol ortalaması) Güneş'e göre boylam × ufka göre enlem × derinlik hacminde (32 × 96 × 32); faz ve e^{−τ} pikselde. Tümlev hatası 4000 adımlı başvuruya göre çoğunlukla %0,2, en çok %0,7 (piksel başına 24 düzgün adım: en çok %2,2); enlem ve boylam arası doğrusal | `Engine/Graphics/Pbr/AerialShaders.h`, `PbrRenderer::RenderAerial` | Hillaire 2020, CGF 39(4) (aerial perspective volume, sky-view LUT); Nishita 1993; elipsoit → küre gerilmesi: afin dönüşüm (yol uzunluğu farkı ≤ %0,34) |
| Saha ortofotosunun ışınım eşlemesi: koyu nesne çıkarma (pus), ~12 km ölçekte doğrusal parlaklık kazancı | `example/AyGorevi/Tools/build_imagery_pyramid.py` (`match_radiance`) | Chavez 1988, Remote Sensing of Environment 24 (dark-object subtraction); göreli ışınım eşlemesi: mozaik üretiminde ölçünlü yöntem | görüntü tabandan 3–5 kat parlaktı |
| Blok sıkıştırma BC7 (kip 5 ve 6; uçlar ana eksene izdüşümle): öbek renk dokusu | `Engine/Graphics/RenderCore/BlockCompression.h/.cpp` | Microsoft, BC7 Format Mode Reference; van Waveren 2006, Real-Time DXT Compression | kayıplı (ortalama hata ~1/255) |
| Bulut katmanı: ince küresel kabuk, örtü haritası = donukluk α (tek kanal, 16384×8192; geniş yapı dikişsiz birleşik haritadan, ince ayrıntı 1 km paftalardan çok bantlı harmanlamayla: Burt & Adelson 1983, `Tools/prepare_earth_maps.py`); mip düzeyi kabuk noktasının ekran türevinden, boylam dikişinde türev sarılır (SampleGrad); görüş ışınının kabuğa giriş noktası, yerde kabuğun gölgesi (1 − α), Lambert bulut | `Engine/Graphics/Pbr/PbrShaders.h` (CloudCoverage), `PbrRenderer.cpp` (kare sabitleri 46..49) | NASA Blue Marble bulut örtüsü (Stöckli ve ark. 2005); ışın–küre: Haines ve ark. 2019 | yaklaşık: hacimsel bulut yerine sabit yükseklikte (5 km) ince katman |
| Hacimsel bulut: örtü haritasıyla eşiklenen Perlin–Worley gürültüsünde ışın yürütme (boşlukta kaba, bulutta ince adım), Beer–Lambert sönümü (σ = 0,03 1/m), altı oktavlı çoklu saçılma, iki loblu Henyey–Greenstein fazı; pikselden küçük bulutta yarı sonsuz ortamın kapalı çözümü (Lommel–Seeliger) | `Engine/Graphics/Pbr/CloudShaders.h`, `CloudNoise.cpp` | Schneider & Vos, SIGGRAPH 2015; Hillaire, SIGGRAPH 2016 §5.6; Wrenninge vd. 2013; Henyey & Greenstein 1941 |
| Katmanlı bulut (**yaklaşık yöntem**, onaylı 2026-12-27): aynı yoğunluk alanı 12 iç içe yarı saydam kürede | `Engine/Graphics/Pbr/CloudShaders.h` | hacimsel yöntemin seyrek örneklemesi |
| Bulut gölge haritası: kamera altındaki yer parçasından güneşe giden ışının bulut içindeki geçirgenliği (8 örnek), dışında ince örtünün gölgesi | `Engine/Graphics/Pbr/CloudShaders.h` CloudShadowTexel, CloudShadowAt | Hillaire, SIGGRAPH 2016 §5.8 |
| Atmosfer tabanı = referans elipsoit (Dünya: WGS 84), çarpıştırıcının ortalama yarıçapı değil | `Engine/Physics/CelestialBodies.cpp` (AtmosphereOf) | NIMA TR8350.2 | |
| Gizli çizgi gösterimi: yörünge/tünel çizgisinin cisim arkasındaki kısmı ters derinlik testiyle (GREATER) soluk | `Runtime/Rendering/SceneView.cpp`, `DrawCommand.h` (DepthMode::Occluded) | Real-Time Rendering 4. bs. §15.4 | |
| Yörünge göstergesi: kameraya göreli çift duyarlıkla perspektif izdüşüm, yakın düzlem kırpması, ekran kırpması (Liang–Barsky); gizli çizgi gözden noktaya doğru parçası–küre kesişimiyle | `Runtime/UI/OrbitOverlay.cpp` | Foley ve ark., *Computer Graphics: Principles and Practice*, 2. bs., §3.12.4, §6.5.3; Ericson §5.3.2; Real-Time Rendering 4. bs. §15.4 | |
| Yerberi/yeröte (e vektörü, r_p = h²/μ/(1+e), r_a = h²/μ/(1−e)), harita kadrajı a(1+e) | `Runtime/UI/OrbitOverlay.cpp`, `Runtime/Camera/MapView.cpp` | Curtis §2.5–2.7 | |
| Etiket çakışması: öncelikli açgözlü yerleşim, ekranda 30 px içindeki işaretler kümelenir ("+N"); apsis ve LVLH yazıları ekrandaki boya bağlı (uzaklığa göre ayrıntı) | `Runtime/UI/CelestialHud.cpp`, `PilotHud.cpp`, `OrbitOverlay.cpp`, `CombatHud.cpp` | Christensen, Marks & Shieber, "An Empirical Study of Algorithms for Point-Feature Label Placement", ACM TOG 14(3), 1995 | |
| Yörünge göstergesi: kamera bir gök cisminin etki küresindeyse (Laplace r_SOI = a (μ/μ_ana)^(2/5)) cismin kendi yörüngesi çizilmez (Tab ile seçilmediyse); vurgu ve hız oku yalnız Tab hedefinde | `Engine/Orbital/OrbitSelection.cpp` (SphereOfInfluence), `Runtime/UI/OrbitOverlay.cpp` | Bate, Mueller & White, *Fundamentals of Astrodynamics* (1971) §7.4; Curtis §8.2 | |
| İşlem sonrası girişi sonlu: NaN → 0, ±∞ / fp16 taşması → [0, 65504] (bloom süzgeci ve Karis ağırlığında NaN yayılmasını önler) | `Engine/Graphics/PostProcess/PostProcessChain.cpp` (Finite) | IEEE 754-2008 minNum/maxNum; IEEE 754 binary16 en büyük sonlu değer; Unreal Engine bloom kurulumu | |
| Uzayda kamera pozlaması gelen ışık ölçümüyle: EV100 = log2(E·100/250) (düz alıcı, C = 250), E = ν·E_güneş + Σ I/d² (kameradaki Güneş ve yakındaki lambalar); ν: Güneş diskinin gök cismince örtülmeyen payı (konik gölge, yarı gölgeli); alt sınır EV100 = −1,1 (f/1,4, 1/30 s, ISO 12800); atmosfer içinde yansıyan ölçüm | `Runtime/Rendering/IncidentMeter.cpp`, `Engine/Graphics/PostProcess/PostProcessChain.cpp` | ISO 2720:1974 (gelen ışık ölçer kalibrasyonu); Montenbruck & Gill, *Satellite Orbits* §3.4.2 (konik gölge); Karis 2013 (nokta ışık penceresi) | |
| Araç lambalarının gölgede kısılması: çarpan max(ν, 75 cd/m² / gündüz ışıklılığı) (**yaklaşık**: gerçek kısıcı eğrisi yerine doğrusal pay) | `Runtime/Rendering/IncidentMeter.cpp` (`LampDimming`), `PbrSceneRenderer.cpp` | ILP PLG05, *The Brightness of Illuminated Advertisements* (gece ışıklılık sınırları) | |
| Öbek normali: teksel, yükseklik haritası pikselinin dörtte birinden inceyse 4×4 kutu ortalaması yerine orta nokta (hata O(Δ²)); öbek renk dokusu veri pikselinin yarısından ince örneklenmez | `Runtime/Rendering/PlanetRenderer.cpp` | Orta nokta kuralı (sayısal tümlev); örnekleme kuramı: *Real-Time Rendering* 4. bs. §5.4 | |
| Kararlı ışın–küre kesişimi | `Engine/Graphics/Pbr/AtmosphereShaders.h` | Haines ve ark. 2019, *Ray Tracing Gems* böl. 7 | |
| Tam ekran ışın yönü (ters görüş × izdüşüm) | `Engine/Graphics/Pbr/PbrRenderer.cpp` | RTR 4. bs. §4.7 | |
| Yıldız kataloğu | `Engine/Graphics/Pbr/StarField.h` | Yale Bright Star Catalogue 5. bs. (Hoffleit & Warren 1991) | |
| B−V → sıcaklık | `Engine/Graphics/Pbr/StarField.h` | Ballesteros 2012, EPL 97 | |
| Yıldız özdevinimi: p(t) = norm(p + (μα* ê_α + μδ ê_δ) t), J2000.0 → sahne tarihi | `Engine/Graphics/Pbr/StarField.cpp` (ApparentDirection) | Meeus, *Astronomical Algorithms* böl. 21; ESA Hipparcos Cilt 1 §1.2.8 | doğrusal (dik hız ve paralaks ihmal; BSC için yüzyıllarda < 1″) |
| Yıldız nokta yayılım işlevi: normalize Gauss w = e^(−r²/2σ²)/(2πσ²), 3σ'da kesik, akı korunur; hâle bloom zincirinden | `Engine/Graphics/Pbr/StarField.cpp` | RTR 4. bs. §12.2 (süzgeç çekirdekleri); Stetson 1987 PASP 99 (PSF fotometrisi) | |
| Gök arka planı: J2000 eşdikdörtgen HDR (u = 0,5 − α/2π, v = 0,5 − δ/π); kuzey gök kutbu ışıklılığı L = E₀·10^(−0,4μ)/Ω″, μ = 23,28 V mag/″² | `Engine/Graphics/Pbr/StarField.cpp` (LoadBackground, PolarCapLuminance), `Assets/Sky/milkyway_2020_4k.hdr` | NASA SVS Deep Star Maps 2020 (Gaia DR2); Nawar ve ark. (arXiv:1011.2941); Leinert ve ark. 1998 A&AS 127 | yaklaşık: kutup ölçümü V < ~11 yıldızları da içerir, dokuda çıkarılmış Hipparcos/Tycho yıldızlarının payı ayrılmaz |
| Ekvator → galaktik dönüşüm (test sağlaması) | `tests/SkyTests.cpp` | ESA Hipparcos Cilt 1 §1.5.3, Denk. 1.5.11 | |
| Güneş merkezli çerçevede Güneş nokta ışık: E = I/d², I = E☉(1 AU)·AU² | `example/AyGorevi/Tools/SceneBuilder/MissionScenes.cpp` (BuildSolarSystemScene), `Runtime/Rendering/PbrSceneRenderer.cpp` (LightingFrom) | ters kare yasası; IAU 2012 B2 (AU) | menü sahnesinde gezegen boyutları şematik (×1500, Güneş ×5) |
| Standart atmosfer: 0–86 km yedi katman, jeopotansiyel yükseklik, hidrostatik basınç, ρ = P M₀/(R* T_M), ses hızı; 86–1000 km tablo yoğunluğu, üstel ara değerleme | `Engine/Physics/StandardAtmosphere.cpp` | U.S. Standard Atmosphere 1976 (NOAA-S/T 76-1562) Denk. 18, 23, 33a/b, 42, 50; Curtis Ek D.41 | 86 km üstü basınç izotermal kabul (itkiye etkisi < 1 N) |
| Hava verisi: elipsoide göre yükseklik, havaya göre hız (atmosfer cisimle döner), Mach, dinamik basınç | `Engine/Physics/StandardAtmosphere.cpp` (`Aerodynamics::Air`) | Vallado §8.6.2 | rüzgâr yok; yükseklik jeosentrik enlemde elipsoit yarıçapından (200 km'de ~1 m) |
| Sürükleme D = −½ ρ V\|V\| C_D A | `Engine/Physics/StandardAtmosphere.cpp`, `Engine/Vehicle/VehicleController.cpp` | Curtis §11.3 Denk. 11.6 | **yaklaşık:** sabit C_D (Curtis Örnek 11.3), Mach'a bağlı değil |
| Dış basınçta itki F = F_vak − p_a A_e, A_e = (F_vak − F_dz)/p₀; ṁ = F_vak/(Isp_vak g₀) | `Engine/Vehicle/VehicleDynamics.cpp` | Sutton & Biblarz §3.4 Denk. 3-21 | |
| Paralel katlar (yan iticiler birlikte yanar), birlikte ayrılan katlar, katın denetim torku | `Engine/Vehicle/VehicleDynamics.cpp` | Sutton & Biblarz §4.7 | **yaklaşık:** itki yönlendirme gövdeye saf tork (yanal itki bileşeni yok) |
| Azalan itki (katı yakıt): F yanan kütleyle doğrusal; t_b = Isp g₀ m_p ln(F₀/F₁)/(F₀ − F₁) | `Engine/Vehicle/VehicleDynamics.cpp`, `example/AyGorevi/Tools/SceneBuilder/MissionScenes.cpp` | Sutton & Biblarz §2.3 (ṁ = F/(Isp g₀)) | **yaklaşık:** gerçek SRB itki eğrisi yok; kalkış itkisi (NASA 8,8 Mlbf) ve 126 s yanma tutturulur |
| Tırmanma güdümü: düşey + yunuslama tekmesi + sıfır hücum açılı yerçekimi dönüşü; kapalı döngüde θ = a + b τ, RK4 öngörücü, enerji kesmesi, (r, h) hedefine Newton | `Engine/Vehicle/AscentGuidance.cpp` | Wiesel §7.2–7.4; Curtis §11.3; Thomson §8.4 | **yaklaşık:** doğrusal tanjant yasasının küçük açı (doğrusal açı) biçimi; öngörücüde sürükleme yok |
| Güdüm çevrimi: örneklemeli denetim, fizik saatinin ızgarasında sabit 1/30 s (sıfırıncı mertebe tutma: komut çevrimler arasında sabit); yönelim referansı her fizik adımında; ray kademesinde kare başına | `Runtime/Scene/SceneRuntime.cpp` (`GuidanceStep`) | Örneklemeli denetim (sıfırıncı mertebe tutma) | |
| Zamanlı motor kesme: t_go = (hedef − değer) / (itkinin verdiği değişim hızı); tırmanışta dε/dt = v·a, apsis ve giriş yanmasında küçük Δv ile sonlu fark; kesmenin düştüğü adımda itki yanılan kesirle ölçeklenir (aynı impuls ve yakıt) | `Engine/Vehicle/BurnCutoff.h`, `VehicleController::StepPhysics` | Curtis §2.6 (özgül enerji), §6.11; Sutton & Biblarz §4.1 | |
| Apsis manevrası: öğeler ve ortalama anomaliden apsise kalan süre, vis-viva Δv, Ciolkovski yanma süresi, apsis çevresinde ortalanmış eylemsiz sabit yönlü yanma, karşı apsiste kesme | `Engine/Vehicle/ApsisManeuver.cpp` | Curtis Algoritma 4.2, §3.4, §6.3, §6.11; Sutton & Biblarz §4.1 | |
| Giriş arayüzü öngörüsü: EI'de vis-viva hız, cos γ = h/(r v), Kepler denklemiyle EI'ye kalan süre; yerel yatay itkiyle kapalı döngü koridor düzeltmesi | `Engine/Vehicle/EntryTargeting.cpp` | Curtis §2.5–2.7, §3.4, §3.5 | öngörü iki cisim (Ay/Güneş yok); kalan sapmayı EI − 16 dk'daki ince ayar giderir |
| Otomatik pozlamada merkez ağırlıklı ölçüm (Gauss ağırlıklı histogram) ve yüzdelik penceresi | `Engine/Graphics/PostProcess/PostProcessChain.cpp` | Unity HDRP Exposure "Center Weighted" ölçüm; UE4 histogram pozlaması (yüzdelik penceresi); Real-Time Rendering 4. bs. §8.2.1 | |
| Kademeli gezegen görüntüsü: coğrafi pafta piramidi, öbek başına renk dokusu (düzey = öbek teksel açısı), saydamlıkta kaba düzeye iniş (Porter–Duff "over"), geomorph ile ebeveyn rengine karışım; jeosentrik → jeodezik enlem tan φ = tan ψ (a/b)² | `Engine/Assets/ImageryPyramid.cpp`, `Runtime/Rendering/PlanetRenderer.cpp` | Cozzi & Ring 2011 böl. 12–13; OGC WMTS; Ulrich 2002 §5 | |
| Ayrılmış katın serbest uçuşu: ayırma motorları (iki küme, ağırlık merkezine göre kol → tork), şerit yöntemiyle çapraz akış sürüklemesi −½ρC_dc D ds |w| w (yerel hız v + ω×r: dönme sönümü), burunda Munk normal kuvveti ρA|w|u (koni basınç merkezi 2/3 burun boyu), eksenel −½ρC_A A|u|u; Euler denklemleri I ω̇ = T − ω×Iω. C_dc, C_A sabit (onaylı sabit C_D yaklaşımı) | `Engine/Vehicle/VehicleDynamics.cpp` (FreeStageStep), `VehicleController.cpp` | Allen & Perkins, NACA TR 1048 (1951); Nielsen, *Missile Aerodynamics* böl. 3–4; Barrowman 1967; BSM: NASA NTRS 20120001534; LAS JM: NASA Launch Abort System | |
| Egzoz dumanı ve ayrılma motoru alevi (durumsuz parçacıklar): x = x₀ + v_hava t + v₀τ(1−e^{−t/τ}), r = √(r₀² + 4Kt), optik kalınlık τ = τ₀(r₀/r)² (kütle korunumu); τ₀ katı yakıt Al₂O₃ akısından (κ ≈ 760 m²/kg, λ = ṁ_s/u); jet durma noktası C = (v_araç + u_e d̂) τ (araç hızı dahil; itki kesilince sütundaki gaz τ içinde izin ucuna akar, bir anda silinmez), yarı genişlik dr/dx = 0,094, eksik genleşmiş jet r₀ ∝ √(p_e/p_a); Gauss yoğunluklu billboard, α = 1 − e^{−τ}; Güneş geçirgenliği atmosfer LUT'undan, havasal perspektif; parlama toplamalı, üst üste binme sayısına bölünür | `Engine/Effects/ParticleSystem.cpp`, `Engine/Effects/ExhaustEffects.cpp`, `Engine/Graphics/Pbr/ParticleRenderer.cpp` | Reeves 1983 (parçacık sistemleri); Latta, *Building a Million Particle System* (2004); Bohren & Huffman (Mie sönümü); Pope, *Turbulent Flows* §5.1 (yuvarlak jet yayılması) | **yaklaşık:** sabit sabitler (τ, K, p_e = 60 kPa, duman oranı 0,3), sarmalı aydınlatma (0,45 + 0,15 gökyüzü), LAS motoru 5° eğim, τ_merkez 8'de kırpılır |
| Yükseklik: atmosferli merkez cisimde referans elipsoidin jeosentrik enlemdeki yarıçapının üstünde | `Engine/Vehicle/PilotAssist.cpp` | NIMA TR8350.2 (WGS 84) | AirData ile aynı tanım |
| SLS modeli seyreltmesi: köşe kümeleme, normal kovasıyla kenar koruma | `example/AyGorevi/Tools/convert_sls_stl.py` | Rossignac & Borrel 1993 | |
| N-cisim yayıcı (planlama): merkez + üçüncü cisim (dolaylı terimli), Dormand–Prince 5(4) uyarlamalı adım | `Engine/Orbital/NBodyPropagator.cpp` | Montenbruck & Gill §3.2.1 Denk. 3.37; Hairer, Nørsett & Wanner I §II.4–5 | |
| Serbest dönüş Ay geçişi hedeflemesi: atış yöntemi, Newton + sonlu fark Jacobi, Kepler ilk tahmini | `Engine/Orbital/FlybyTargeter.cpp`, `example/AyGorevi/Tools/SceneBuilder/MissionScenes.cpp` | Battin 1999 §7.7; Betts 2010 §1.2; Bate, Mueller & White §7.4 | yerberi düzlemi Ay yörünge düzlemi kabul edilir |
| Yakın geçiş yanması: verilen yönde Δv için tek bilinmeyenli atış (kesen yöntemi, yedekte tarama + ikiye bölme), cismin varış anındaki konumu; yanma içinde yenilenen kesme süresi t_go = m (1 − e^(−Δv/v_e)) / ṁ | `Engine/Orbital/FlybyTargeter.cpp`, `Engine/Vehicle/ApsisManeuver.cpp` | Press ve ark., Numerical Recipes §9.1–9.2; Betts 2010 §1.2; Sutton & Biblarz §4.1 |
| Yol düzeltmesi, iki hedef (cisme en yakın uzaklık ve merkeze dönüş yerberisi): diferansiyel düzeltme, iki bilinmeyenli Newton + sonlu fark Jacobi; yerberi √r_p ölçeğinde ve açısal momentum işaretiyle | `Engine/Orbital/FlybyTargeter.cpp` (SolveFlybyReturn), `Engine/Vehicle/ApsisManeuver.cpp` | Vallado §12.4; Betts 2010 §1.2; Curtis §2.6 |
| Rota öngörüsü: N-cisim yolu (dürtüsel manevra eklenerek; yanma sürerken kalan yanmanın ortasında), adım uçlarındaki konum, hız ve ivmeden beşinci derece Hermite, etki küresi | `Engine/Physics/TrajectoryForecast.cpp` | Hairer, Nørsett & Wanner §II.6; Curtis §6.2; Bate–Mueller–White §7.4 |
| Harita kamerasının eksenleri: yıldızlara sabit M = R(t) R(t₀)ᵀ (sahne ekseni dönse de), yörüngeyle dönen (r̂, ĥ) | `Runtime/Camera/MapView.cpp` | Vallado, *Fundamentals of Astrodynamics and Applications* §3.3 | |
| Yörünge ve rota çizgisinin inceltilmesi: aralık, kirişin sehimi ekranda çeyrek pikselin altına inene dek ikiye bölünür (görüş açısı ve pencere boyu hesaba katılır) | `Engine/Orbital/OrbitPath.h` (`Subdivide`), `Runtime/UI/OverlayProjection.h`, `MapOverlay.cpp`, `OrbitOverlay.cpp` | Foley ve ark., *Computer Graphics: Principles and Practice* §11.2.7 | pay ekran ortasına göredir |
| Rota izleme: öngörülen ve hedeflenen geçiş irtifasının farkı, 5 km basamakla bildirim; planlanmış yanma dürtüsel eşdeğeriyle | `Engine/Physics/RouteMonitor.cpp` | Curtis §6.2 (dürtüsel manevra); aralık ve basamak oyun ayarıdır |
| Kurtarma, merkeze dönüş: v_t² (r²/r_p² − 1) = v_r² + 2 μ (1/r_p − 1/r) üzerinde en küçük \|Δv\| (altın oran), ardından √r_p üzerinde kesen yöntemiyle N-cisim düzeltmesi; Ay'a 100 km'den yakın yol kabul edilmez | `Engine/Orbital/RescuePlanner.cpp` | Curtis §2.5–2.6; Press ve ark. §9.2, §10.2 |
| Kurtarma, başka gezegen: Hohmann geçişinin v∞'u için en az Δv, √(v∞² + 2 μ/r) − v (alt sınır; pencere ve yön uygun sayılır, rota çözülmez) | `Engine/Orbital/RescuePlanner.cpp` | Curtis §8.3; Bate–Mueller–White §8.3 |
| Sabit itki yanması: önceden çözülmüş eylemsiz Δv, süre t = m (1 − e^(−Δv/v_e)) / ṁ, an çevresinde ortalanır | `Engine/Vehicle/ApsisManeuver.cpp` | Curtis §6.2, §6.11 |
| Ray kademesinde yüzeye varış süresi (Kepler denklemi, elips ve hiperbol) | `Engine/Physics/TimeWarp.cpp` | Curtis §3.4, §3.6 |
| Bölüm devri (açık dünya geçişi): canlı durum eylemsiz (J2000) çerçeveye çevrilip yeni sahnenin yerel çerçevesine yerleştirilir (yönelim C = R_yeni·R_canlıᵀ); yalnız yeni sahnedeki konuk cisimler iki cisim Kepler yayılımıyla canlı ana taşınır; zamanlı içerik Δt = (jd_yeni − jd_canlı_çağ)·86400 kaydırılır | `Runtime/Scene/SceneHandoff.cpp`, test `handoff` | Vallado, *Fundamentals of Astrodynamics* §3.7 (çerçeve dönüşümleri); Curtis Alg. 3.4 (evrensel değişken) | |
| Ayrılma dumanı (BSM, LAS, ICPS ayırma motorları): parçacık egzoz hızıyla (0.8 u_e) dar bir koni içinde (yarı açı tan = yayılma · min(genleşme, 3)) yayılır ve Stokes sönümüyle (τ) havaya karışır; kütle akısı m = ṁh/n, tek parçacık optik kalınlığı κm/(πr₀²), ömür sütunun ortak optik kalınlığı 2κṁ/(πL r) ile; ışıyan alev parçacığı yok. Yay/piroteknik ayrılmalarda (kaplama paneli, `stagesepspring`) duman yok | `Engine/Effects/ExhaustEffects.cpp` (SeparationMotors) | Hinds, *Aerosol Technology* böl. 3 (Stokes durma uzaklığı); Seinfeld & Pandis böl. 15 (kütle sönüm kesiti κ) | |
| Görev zaman çizelgesi: MET = (jd_çağ − jd_kalkış)·86400 + t; olay toleransı clamp(0.03·|T|, 5 s, 120 s); algılayıcılar (havalanma, en büyük dinamik basınç, ayrılma, motor kesme, eklenti açılması) | `Engine/Gameplay/MissionTimeline.cpp`, `Runtime/UI/MissionTimelineHud.cpp` | NASA Artemis II basın kiti (olay zamanları) | |
| Seçili hedefin yörüngesi: anlık durumdan iki cisim koniği (oskülatör elemanlar); ε = v²/2 − μ/r < 0 ise elips tam kapalı, değilse kol etki alanında biter; gezegen/doğal uydu durumu efemeristen, hız merkezi farkla | `Engine/Orbital/OrbitSelection.cpp`, `Runtime/Rendering/SceneView.cpp` | Curtis, *Orbital Mechanics for Engineering Students* §2–4; Vallado §2.2 | |
| Kaçış kulesi atma motoru alevi: dört lüle, lüle başına 44,5 kN; A* = F/(C_F p₀) ile ağız yarıçapı (p₀ = 6 MPa, C_F ≈ 1,5, ε = 4, dışa eğim 35°: yayımlanmamış, yakın değer varsayımı); jet şekli lüle gaz dinamiğinden | `example/AyGorevi/Tools/SceneBuilder/MissionScenes.cpp`, `Engine/Effects/RocketPlume.cpp` | NASA, Launch Abort System (40 000 lbf, ~1,5 s); Sutton & Biblarz, *Rocket Propulsion Elements* §3 | varsayım |
| Gece ışıkları ayrıntısı: pan-sharpening (Brovey dönüşümü): ton kaba küresel gece dokusundan (g / L_g), doğrusal parlaklık ince pafta piramidinden (öbek dokusunun alfasında √L); kaynaklar ortalama parlaklık eşlemesiyle aynı ölçekte | `Runtime/Rendering/PlanetRenderer.cpp`, `Engine/Graphics/Pbr/PbrShaders.h`, `example/AyGorevi/Tools/build_night_pyramid.py` | Gillespie, Kahle & Walker 1987 (*Remote Sensing of Environment* 22); Pohl & Van Genderen 1998 | |
| Yanıp sönen ışıklar: dönem/yanık süre/faz, sahne saatine bağlı (belirlenimci); şiddet I (cd) → nokta ışık E = I/d², lamba küresi L = I/(πr²). Soyuz fenerleri küçük tekne seyir feneri değerleri (0,9 / 4,3 cd; uzay aracı için yayımlanmış değer yok, yakın değer) | `Engine/Effects/BlinkingLights.h`, `example/AyGorevi/Tools/SceneBuilder/MissionScenes.cpp` | FAA 14 CFR 25.1385–25.1401; COLREG 1972 Ek I §8 | |
| Orion itici jetleri: ana motor, 24 RCS ve 8 yardımcı itici SLS motorlarıyla aynı jet modeliyle (çıkış durumu p₀, ε, γ'dan; boşlukta saydam gaz, Mach diski yok). p₀/ε: OMS-E 0,86 MPa / 55, R-4D-11 0,70 MPa / 300, 220 N itici ~1,0 MPa / ~150 (yakın değer). Bölüm devrinde RCS eyleyicileri birleşik sahnedeki iticilerden yeniden bağlanır | `example/AyGorevi/Tools/SceneBuilder/MissionScenes.cpp` (AddOrionThrusters), `Runtime/Scene/SceneHandoff.cpp`, `Engine/Effects/RocketPlume` | Aerojet AJ10-190 (Space Shuttle OMS), Aerojet Rocketdyne R-4D-11 veri sayfası; Sutton & Biblarz, *Rocket Propulsion Elements* böl. 3 | |
| Pozlama ölçümü göz parlamasından önce: parlama ekran beyazını aşan ışığı dağıttığından sonradan ölçüm parlak nesneyi kırpılmış görür ve pozlamayı kaçırır (geri besleme) | `Engine/Graphics/PostProcess/PostProcessChain.cpp` | Spencer ve ark. 1995; Real-Time Rendering 4. bs. §8.2.1 | |
| ISO UTC → Jülyen günü | `Runtime/Project/MissionPackage.cpp` | Meeus böl. 7 | |
| Radiance HDR (RGBE) okuma | `Engine/Assets/ImageLoader.cpp` (LoadHdrFile), `example/AyGorevi/Tools/convert_exr_to_hdr.py` | Ward 1991, *Graphics Gems II* "Real Pixels"; OpenEXR belirtimi (HALF, ZIP) | |
| Planck → CIE XYZ → sRGB | `Engine/Graphics/Pbr/StarField.cpp`, `Engine/Simulation/BlackHoleRenderer.cpp` | Wyman, Sloan & Shirley 2013, JCGT 2(2); IEC 61966-2-1 | |
| Değer gürültüsü, fBm | `Engine/Assets/ProceduralTextures.h/.cpp` | Perlin 1985, 2002; Ebert ve ark., *Texturing & Modeling* böl. 2 | |
| Işın–üçgen kesişimi (seçim) | `Editor/ScenePicking.h` | Möller & Trumbore 1997; RTR §22.8 | |
| Ekran uzayı hatası ile LOD | `Engine/Geometry/PrimitiveFactory.cpp` | Cozzi & Ring §12 | |

## Bilimsel benzetimler (`Engine/Simulation`)

| Hesaplama | Dosya | Kaynak | Yaklaşık |
| --- | --- | --- | --- |
| Karolu doğrudan toplama (GPU N-cisim) | `Engine/Simulation/NBodySimulation.h/.cpp` | Nyland, Harris & Prins, GPU Gems 3 böl. 31 | |
| Plummer yumuşatması | `Engine/Simulation/NBodySimulation.h` | Aarseth 1963; GPU Gems 3 denk. 31-4 | yaklaşık (yumuşatma) |
| Leapfrog (kick-drift-kick) | `Engine/Simulation/NBodySimulation.h` | B&T §3.4.1; Springel 2005 | |
| Galaksi kurulumu (disk, bulge, halo) | `Engine/Simulation/NBodySimulation.h/.cpp` | Hernquist 1990, 1993; Freeman 1970; Toomre 1964; Spitzer 1942; B&T 2.165, 3.100, 4.215, 4.228, 6.71 | |
| Yutak parçacıkları, kara delik birleşmesi | `Engine/Simulation/NBodySimulation.h/.cpp` | Bate, Bonnell & Price 1995; Springel, Di Matteo & Hernquist 2005 | |
| Kayıp konisi J < 4GM/c | `Engine/Simulation/NBodySimulation.h/.cpp` | Shapiro & Teukolsky 1983 §12.4; MTW §25.5 | |
| Yerel Küme başlangıç koşulları | `Engine/Simulation/NBodySimulation.h/.cpp` | van der Marel ve ark. 2012, ApJ 753, 9 | |
| Virial aşırı yoğunluk Δ_vir | `Engine/Simulation/NBodySimulation.cpp` | Bryan & Norman 1998; Klypin ve ark. 2011 | |
| Galaksi merkezi (daralan küre) | `Engine/Simulation/NBodySimulation.h/.cpp` | Power ve ark. 2003 §2.5 | |
| Karşılaşma geometrisi | `Engine/Simulation/NBodySimulation.h` | Toomre & Toomre 1972 | |
| Kerr boş jeodezikleri, ZAMO kamera | `Engine/Simulation/BlackHoleRenderer.h/.cpp` | Carter 1968; James ve ark. 2015 (A.9–A.15); Bardeen, Press & Teukolsky 1972 | |
| ISCO yarıçapı | `Engine/Simulation/BlackHoleRenderer.cpp` | Bardeen, Press & Teukolsky 1972, denk. 2.21 | |
| İnce disk akısı | `Engine/Simulation/BlackHoleRenderer.h/.cpp` | Page & Thorne 1974; Luminet 1979 | |
| Adım boyu denetimi | `Engine/Simulation/BlackHoleRenderer.cpp` | Chan, Psaltis & Özel 2013 §3 | |
| Doğrusallaştırılmış Einstein denklemleri, dalga denklemi | `Engine/Simulation/GravitationalWaves.h/.cpp` | Carroll 2004 §7.1–7.4; Maggiore 2008 §1.1–1.3, §3.1 | |
| Newton alanının gerilmesi | `Engine/Simulation/GravitationalWaves.h/.cpp` | Landau & Lifshitz §96 | |
| Sarmal yörünge, kuadrupol ışınım tepkisi | `Engine/Simulation/GravitationalWaves.h/.cpp` | Peters 1964, Phys. Rev. 136 | |
| TT izdüşümü | `Engine/Simulation/GravitationalWaves.cpp` | Maggiore 2008 denk. 1.39; Schutz 2009 §9.1 | |

## Savaş (`Engine/Combat`, `Runtime/Combat`): ISS savunması

Kaynak ayrıntıları: `Kaynaklar/Kaynaklar.md` "ISS savunması" bölümü.

| Hesaplama | Dosya | Kaynak | Yaklaşık |
| --- | --- | --- | --- |
| Parçalanma: N = 0,1 M^0,75 Lc^−1,71, Lc'nin ters kuvvet yasasıyla örneklenmesi, kütle kapanışı (kalan kütle büyük parçalara) | `Engine/Combat/Fragmentation.cpp` | NASA SBM: Johnson vd. 2001; Krisko ODQN 15(4) 2011 | |
| Felaket eşiği ½m v²/M_t ≥ 40 J/g; felaket dışında M = m_p v² (km/s) | `Engine/Combat/Fragmentation.cpp`, `CombatSystem::RamCheck` | Krisko 2011 | |
| Alan–boyut A(Lc), uzay aracı A/m ikili normal dağılımı ve küçük parça normali, 0,08–0,11 m doğrusal geçiş | `Engine/Combat/Fragmentation.cpp` | Johnson vd. 2001; ESA NASA-breakup-model-cpp ile denetlendi | |
| Parça Δv: log₁₀Δv ~ N(0,9χ + 2,9; 0,4), χ = log₁₀(A/m) | `Engine/Combat/Fragmentation.cpp` | Johnson vd. 2001 | |
| Mermi ve parçalar test parçacığı: hız-Verlet, kütleçekim ivmesi fizik dünyasından | `Engine/Combat/CombatSystem.cpp`, `PhysicsWorld::TestParticleAcceleration` | Hairer, Lubich & Wanner, *Geometric Numerical Integration* §I.1 | |
| Mermi yolu–yönlü kutu kesişimi (dilim yöntemi), ışın–kutu | `Engine/Combat/Ballistics.cpp` | Ericson §5.3.3 | |
| Geri tepme ve çarpma: momentum korunumu; çarpma enerjisi ½μv_r² | `Engine/Combat/CombatSystem.cpp` | Goldstein §1.2 | |
| Önleme yönü: sabit nokta yinelemesi (mermi uçuş süresi ↔ hedef konumu) | `CombatSystem::Lead` | Zarchan böl. 2 (çarpışma üçgeni) | |
| Gerçek orantılı seyrüsefer a = N V_c Ω × r̂ (önleyici, dron) | `Engine/Combat/Ballistics.cpp`, `CombatAutonomy.cpp` | Zarchan böl. 2, 8 | |
| Gauss ışını yarıçapı ve açıklık oranı | `Engine/Combat/Ballistics.cpp` | Siegman §17 | |
| Lazer ısısı: C dT/dt = P(1/η − 1) − εσA(T⁴ − T_bat⁴) | `Engine/Combat/CombatSystem.cpp` | Gilmore böl. 2 | |
| Lazer lekesinin parlaklığı: Planck ışıması, CIE 1924 V(λ) ile ışık şiddeti | `Engine/Combat/CombatSystem.cpp` | CIE 1924; Wyszecki & Stiles | |
| Lazer lekesinin rengi: Planck eğrisinden üç dalga boyu örneği (R, G, B) | `Engine/Combat/CombatSystem.cpp` | — | **Yaklaşık yöntem** (onay bekliyor; doğrusu CIE 1931 renk eşleme işlevleriyle XYZ → sRGB) |
| Avcı: duruş uzaklığında kayan kip / aç-kapa frenleme yasası (v² = 2a d) | `Engine/Combat/CombatAutonomy.cpp` | Kirk, *Optimal Control Theory*, 1970, §5.4 (zaman-optimal aç-kapa); Utkin, *Sliding Modes in Control and Optimization*, 1992 | |
| Dalga yerleşimi: LVLH çerçevesinde, hız v_iss + ω × r (birlikte dönen çerçeve) | `Runtime/Combat/EncounterDirector.cpp` | Curtis §7.2 (göreli hareket) | |
| Ağ sökme kiti: ağır cisme göre geri itki, yerberi düşürme | `CombatSystem::PreStep` | Curtis §6.3 (teğet itki) | |

## Oyun motoru düzeni

| Konu | Dosya | Kaynak |
| --- | --- | --- |
| Bileşen tabanlı nesne modeli | `Engine/Scene/Scene.h` | Gregory §16.2 |
| Güncelleme sırası | `Runtime/Scene/SceneRuntime.h`, `Engine/Gameplay/GameplaySystem.h` | Gregory §16.6 |
| Nesne dosyası (prefab) | `Engine/Scene/ObjectAsset.h` | Gregory §16.3 |
| Geri al / yinele (memento) | `Editor/EditorHistory.h` | Gamma ve ark., *Design Patterns*, 1994 |
| Yarım duyarlık çevirisi | `Engine/Math/Half.h` | IEEE 754-2008 |
| MIDI iletileri | `Runtime/Audio/MidiAudio.cpp` | MIDI 1.0 Detailed Specification, 1996 |
| Pozlama: EV100 ↔ ölçek, kamera (ISO 2720 ölçüm) ve göz (Krawczyk anahtarı) | `Engine/Graphics/PostProcess/PostProcessChain.cpp` | Lagarde & de Rousiers, *Moving Frostbite to PBR*, 2014; ISO 2720:1974; Krawczyk ve ark., EGSR 2005 |
| Skotopik görme (gece mavi kayması, renk kaybı) | `Engine/Graphics/PostProcess/PostProcessChain.cpp` | Larson, Rushmeier & Piatko, IEEE TVCG 3(4), 1997 |
| Ton eşleme: AgX, Khronos PBR Neutral | `Engine/Graphics/PostProcess/PostProcessChain.cpp` | T. Sobotka, AgX (2023); Khronos PBR Neutral Tone Mapper, 2024 |
| Enerji korunumlu bloom (eşiksiz) | `Engine/Graphics/PostProcess/PostProcessChain.cpp` | Jimenez, *Next Generation Post Processing in Call of Duty: AW*, SIGGRAPH 2014 |
| Çevre ışığı: SH9 ışınım sondası (gök + yer yansıması; YAKLAŞIK: sabit Bond albedosu 0,30); izdüşüm toplamı Σ_y(Σ_x) iki geçişte | `Engine/Graphics/Pbr/EnvironmentProbe.cpp` | Ramamoorthi & Hanrahan, SIGGRAPH 2001 |
| Aynasal ortam: GGX önem örneklemesiyle önceden süzülmüş harita (split sum; 6 pürüzlülük katmanı) | `Engine/Graphics/Pbr/EnvironmentProbe.cpp` | Karis, *Real Shading in Unreal Engine 4*, SIGGRAPH 2013 |
| Işıyan parçacık: Gauss yoğunluklu ince gazın kiriş integrali e^{−6d²} | `Engine/Graphics/Pbr/ParticleRenderer.cpp` | Optik olarak ince ortamda ışınım aktarımı (Chandrasekhar, *Radiative Transfer*, 1960) |
| Pozlama dengelemesi (sahne, ±EV) | `Engine/Scene/Scene.h`, `Player/RunGame.cpp` | Lagarde & de Rousiers, 2014 |
| Buruşuk folyo (MLI) dokusu: Voronoi hücrelerinde eğimli düzlemler | `example/AyGorevi/Tools/vehicle_textures.py` | Worley, *A Cellular Texture Basis Function*, SIGGRAPH 1996 |
| PNG yazıcı (deflate, sabit Huffman, LZ77) | `Engine/Assets/ImageWriter.cpp` | RFC 1950, RFC 1951; PNG Spec. (W3C, 2003) |
| Gök doğrulama: UTC → JD, jeodezik → jeosentrik enlem, ufuk az/yük, piksel izdüşümü | `Runtime/Capture/SkyTelemetry.cpp` | Meeus, *Astronomical Algorithms* 2. bs., böl. 7, 13; WGS 84 |
| Bağımsız Güneş konumu (doğrulama aracı) | `example/AyGorevi/Tools/sky_overlay.py` | NOAA Solar Calculator (Meeus böl. 25 kısaltılmış) |
| IAU dönme modeli: W, Q düğümünden (RA = α₀ + 90°) ölçülür | `Engine/Math/CelestialMath.h`, `Engine/Physics/CelestialFrame.cpp` | Archinal ve ark., IAU WGCCRE 2015, *Celest. Mech. Dyn. Astr.* 130:22 (2018) |
| Eyleyici kuvvet ve torku τ = r × F + κF (κ: pervane tepki torku / itki), kütle akışı Σ uF/(Isp g₀); araç RCS'i iticilerden türetilir (eğik nozulların yan etkileri dahil) | `Engine/Physics/Actuators.cpp`, `Engine/Vehicle/VehicleDynamics.cpp` | Goldstein, *Classical Mechanics* 3. bs., §1.2; Wie, *Space Vehicle Dynamics and Control* 2. bs., §7.2; Beard & McLain, *Small Unmanned Aircraft* §4.3; Sutton & Biblarz §2.3 |
| Yönlendirilebilir motor (TVC) dağıtımı: ∂τ/∂δ = r × T(ê × d̂) doğrusallaştırması, ağırlıklı (W = diag δ²ₘₐₓ) sönümlü sahte ters + doyanı sabitleyip yeniden dağıtma, denge açısı (kütle merkezi kaymasının torku τ₀ çıkarılır); kuvvet tam Rodrigues dönmesiyle; kütle merkezi Σmᵢrᵢ/Σmᵢ; açı sınırları RS-25 ±10,5°/±8,5°, SRB ±5° ve 5°/s (Shuttle değerleri) | `Engine/Physics/Actuators.cpp` (GimbalEngine), `Engine/Vehicle/VehicleDynamics.cpp` | Bordignon & Durham 1995 (JGCD 18(5), yeniden dağıtılmış sahte ters); Wie §7; NASA TM-81226/NTRS-19810002597 (SRB TVC); NAS-04-015 | **yaklaşık:** SLS'ye özgü açı sınırı yayımlanmamış, Shuttle değerleri kullanıldı; RS-25 açı hızı sınırsız |
| Piksel altı parçacık: yansıtılan yarıçap < 1 piksel ise 1 piksel çizilir, görünürlük kaplanan alan oranıyla (r_px²) çarpılır; uzaktaki iz kaybolmaz, toplam örtme korunur | `Engine/Graphics/Pbr/ParticleRenderer.cpp` | Persson, *Phone-wire AA* (GPU Pro 2012); yıldız PSF'si ile aynı alan korunumu | |
| Göz parlaması (gözün nokta yayılım işlevi): P(θ) = 0,384 f₀ + 0,478 f₁ + 0,138 f₂, f₁ = 20,91/(θ+0,02)³, f₂ = 72,37/(θ+0,02)² (birim katı açı başına, θ°); yalnız ekran beyazının üstündeki ışık saçılır (göz ekrana kendi çekirdeğini zaten uygular); 1/8 çözünürlükte tam toplam, kaynak hücresinde CDF ortalaması, f₂ birim integral açısında (74,2°) kesilir; ekran beyazı ton eşleyicinin 0,99 çıktı girdisi | `Engine/Graphics/PostProcess/PostProcessChain.cpp` (GlareExcess/Tiles/Glare/Add) | Spencer, Shirley, Zimmerman & Greenberg 1995, *Physically-Based Glare Effects for Digital Images*, SIGGRAPH; Vos 1984 (CIE kamaşma: L_v = 10E/θ², karşılaştırma) | yalnız göz algılayıcısında |
| Güneş diskinin ışıklılığı L = E/Ω, Ω = π(1 − √(1 − (R/d)²)) (küresel başlık); RGBA16F üst sınırı 6·10⁴'te kırpılır | `Runtime/Rendering/PbrSceneRenderer.cpp`, `Engine/Graphics/Pbr/PbrShaders.h` | Real-Time Rendering 4. bs. §8.1.1 (ışıklılık–aydınlık) | |
| Gerçek ölçek görüş açısı φ = 2 atan(h / 2D) (h görüntü alanının ekrandaki boyu, D göz uzaklığı; ekran boyu EDID'den) | `Runtime/Camera/RealScale.cpp` | Real-Time Rendering 4. bs. §4.7.2 | ayar: "Gerçek ölçek görüş açısı" |
| Roket egzoz jeti gaz dinamiği: çıkış Mach sayısı A/A* bağıntısından, p_e = p₀ / (1 + (γ−1)/2 M²)^(γ/(γ−1)); tam genişlemiş jet M_j = √(2/(γ−1)((p₀/p_a)^((γ−1)/γ) − 1)), D_j kütle korunumundan; şok hücresi aralığı L_s = 1,306 √(M_j² − 1) D_j | `Engine/Effects/RocketPlume.cpp` | Anderson, *Modern Compressible Flow* 3. bs. §5.4; Tam & Tanna 1982 (Prandtl–Pack); RS-25 ε 69,5, p₀ 3010 psia: NTRS 19860012108; RSRM ε 7,72: NASA Shuttle SRB Overview | test: `NebulaTests plume` |
| Egzoz jeti çizimi: ışıyan ve soğuran ortamda ışın yürütme, L += T S (1 − e^{−κΔs}) + T j_d Δs; κ ∝ (r_e/r)² e^{−x/L_c} e^{−2ρ²/r²}; Mach diskleri L_s aralığında; önçarpımlı "over" karışımı. YAKLAŞIK: karışma açısı, elmas genişliği, dış basınçla elmas parlaklığı, SRB ışıklılığı (2500 K kara cisim × 0,25 salım). Işın aralığı jetin sınır konisiyle (1,5 r) daraltılır; Mach diski olmayan jette 28, olanda 96 adım | `Engine/Graphics/Pbr/PlumeRenderer.cpp`, `Runtime/Rendering/PbrSceneRenderer.cpp` | Real-Time Rendering 4. bs. §14.3 (katılımcı ortam); Porter & Duff 1984; Planck × CIE V(λ) | |
| Jeodezi (WGS 84): a = 6 378 137 m, 1/f = 298,257223563, b = a(1 − f); jeodezik (φ, h) Bowring yinelemesiyle, yerel düşey elipsoit normali; ufuk eğrisi elipsoidin kutup ekseninde a/b ölçeklenmesiyle küreye indirgenir | `Engine/Math/Geodesy.h`, `Physics/StandardAtmosphere.cpp`, `Vehicle/PilotAssist.cpp`, `Runtime/UI/CelestialHud.cpp` | NIMA TR8350.2 (WGS 84, 3. bs.); Bowring 1976 | test: `NebulaTests geodesy` |
| Ayrılan parçanın tam eylemsizlik tensörü: ω̇ = I⁻¹(τ − ω × Iω), darbe yanıtı R I⁻¹ Rᵀ; ince silindir kabuk parçası (servis modülü kaplaması) I_u = m(H²/12 + R²⟨sin²θ⟩), I_t = m(H²/12 + R²⟨cos²θ⟩ − d²), I_Y = m(R² − d²), d = R sin α / α | `Vehicle/VehicleDynamics.cpp` (FreeStageInertiaTensor), `Physics/CapsuleContact.cpp`, `example/AyGorevi/Tools/SceneBuilder/MissionScenes.cpp` | Wie, Space Vehicle Dynamics and Control §5.1; Meriam & Kraige, Dynamics, App. B (kabuk eylemsizliği) | ayırma yay itkisi varsayım (yayımlanmamış) |
| Menteşeli eklenti zinciri (güneş paneli kanatları): R = R_eb · M · Rot(a, θ) · Rot(a_iz, φ), x = x_eb + R_eb·p (Rodrigues); açılma θ(t) kinematik programı s(u) = 3u² − 2u³; Güneş izleme φ* = atan2(s·(a × n⊥), s·n⊥), hız sınırlı | `Vehicle/Appendages.cpp`, `example/AyGorevi/Tools/SceneBuilder/MissionScenes.cpp` (Yörünge) | Craig, *Introduction to Robotics* §2 (dönüşüm zinciri); NASA Artemis II kalkış günü akışı (T+18–24 dk) | mekanizma (motor, yay, sönüm) modellenmez, açı programı önceden belirlenmiş; süreler ve 0,5°/s izleme hızı varsayım |
| Hareketli eklentili gövde dinamiği: I = I_gövde + Σ (R I_c Rᵀ + m(\|c\|²E − c cᵀ)), h_rel = Σ (I_c ω_rel + m c × ċ); I ω̇ = τ − İ ω − ḣ_rel − ω × (I ω + h_rel). İ, h_rel, ḣ_rel önceden belirlenmiş açı programından merkezi sonlu farkla (ε = 0,02 s) | `Vehicle/Appendages.cpp` (`BodyProperties`), `Vehicle/VehicleDynamics.cpp`, `Vehicle/VehicleController.cpp`; test `appendage` | Hughes, *Spacecraft Attitude Dynamics* §3.3 (değişken kütle dağılımlı cisim); paralel eksen teoremi | kanat kütleleri varsayım (kanat başına 100 kg: kök 40, paneller 30'ar); paneller ince levha; Euler alt adımlı tümleme, açılmada \|H\| korunum hatası tepe momentumun %0,5'inden küçük |
| Ay ışığı: ikinci yönlü ışık. Yön efemeristen; dış atmosfer aydınlığı Ay'ın görünür kadirinden m(α) = −12,73 + 0,026\|α\| + 4·10⁻⁹α⁴ + 5 log₁₀(r_☉ Δ / (1 AU · 384 400 km)), E_Ay/E_☉ = 10^(−0,4 (m + 26,74)); atmosferde Güneş geçirgenliğiyle (gezegen gölgesi dahil) süzülür; Güneş tutulmadayken gölge haritası Ay yönünden | `Physics/CelestialFrame.cpp`, `Graphics/Pbr/PbrRenderer.cpp`, `PbrShaders.h` (HLSL + GLSL) | Krisciunas & Schaefer 1991, PASP 103:1033, denk. 9 (Allen 1976); `extras/docs/Kaynaklar/pdf/Krisciunas-Schaefer-1991_Ay-isigi-parlakligi.pdf` | karşıt konum etkisi (\|α\| < 7°, en çok %35) ve Dünya ışığı yok; Ay'ın yönü cismin merkezinden (ıraklık açısı < 0,5°); Ay ışığı yalnız PBR yüzeylerde (parçacıklar ve gökyüzü saçılması yok) |
| Enerji efektleri: ışın (eksene en yakın uzaklıkla sönen parlama), kalkan küresi (kenarda artan Fresnel benzeri parlaklık + altıgen örgü), şok küresi, patlama topu (gürültülü yoğunlukta ışın yürütme, L += T S (1 − e^{−κΔs})) | `Engine/Graphics/Pbr/EnergyEffectRenderer.cpp` (HLSL + GLSL) | Real-Time Rendering 4. bs. §14.3 (katılımcı ortam), §9.5 (Fresnel) | KURGU görsel; ışıklılıklar oyun değeri. Küresel efektler görüş yönüne dik 8 dilimde, dilim başına derinlik testiyle çizilir (GPU Gems böl. 39, görüşe hizalı dilimleme): topun içindeki/önündeki araç doğru örtülür. Test: gizli yakalama |
| Gezegenden yansıyan ışık: E = A E_☉ (R/r)² cos β, cisim merkezi yönünde uzak nokta ışık | `Runtime/Rendering/PbrSceneRenderer.cpp`, sahnede `planetshine A` | Lambert küresi; A = 0,30: NASA Earth Fact Sheet (Bond) | YAKLAŞIK: gezegen diski tek yön sayılır |
| Kamera sarsıntısı: açı ve öteleme ∝ travma², travma doğrusal söner; gürültü ortak bölensiz sinüs toplamı | `Runtime/Combat/CombatFeedback.cpp` | Eiserloh, "Math for Game Programmers: Juicing Your Cameras With Math", GDC 2016 | yalnız çizim kamerası; ayardan kapatılır |
| Gövdeye bağlı takip kamerası: eksenler b ← normalize(b e^{−6Δt} + b_araç (1 − e^{−6Δt})), yukarı Gram–Schmidt ile dikleştirilir | `Runtime/Scene/SceneRuntime.cpp` (FollowCamera), `Runtime/Camera/OrbitCamera.h` | üstel yumuşatma (kare hızından bağımsız) | test: `arcadeflight` |
| Sentezlenmiş ses efektleri: frekans kiplemesi, süzülmüş gürültü, zarf; uzaklık ve yön (pan) | `Runtime/Audio/SynthAudio.cpp` | Chowning, J. AES 21(7), 1973 (FM sentez) | uzayda ses duyulmaz: KURGU geri bildirim |
| Savaş aracı gövde teması: küre–kutu en yakın nokta, darbe j = −(1 + e) v_n / Σ m⁻¹, e = 0,35 | `Engine/Combat/CombatSystem.cpp` (HullContacts) | Ericson, *Real-Time Collision Detection* §5.1; Mirtich 1996 | dönme etkisi yok (YAKLAŞIK); test: `arcadeflight` |
| Enkaz ve kıvılcımın ortak ivmesi: parçacık x = x₀ + v₀t + ½at², a = kaynağın bulunduğu yerdeki kütleçekim ivmesi (kısa ömürde sabit); başlangıç hızı kaynağın hızı + saçılma | `Engine/Effects/ParticleSystem.cpp`, `Engine/Combat/CombatSystem.cpp` (Gravity, EmitEffect) | Reeves 1983 (parçacık sistemleri); Curtis, *Orbital Mechanics* §2.2 | sabit ivme kısa ömür için YAKLAŞIK |
| Enkazın serbest dönmesi: I ω̇ = −ω × (I ω) (torksuz Euler denklemi, RK4), rastgele başlangıç açısal hızı; ara eksende kararsız takla | `Engine/Combat/CombatSystem.cpp` (Tumble) | Goldstein, *Classical Mechanics* 3. bs. §5.5–5.6 | test: `arcadeflight` |
| Enkazın araca çarpması: adım boyunca yol–kutu kesişimi; μ = mM/(m+M), j = −(1 + ε) v_n μ, ε = 0,4; Coulomb: abs(Δv_t) ≤ 0,3 (1 + ε) abs(v_n); merkez dışı darbe ω += I⁻¹(r × J) | `Engine/Combat/CombatSystem.cpp` (Bounce, Tumble, SparkContacts) | Ericson 2005 §5.3.3; Baraff, SIGGRAPH 1997 ders notları | 400 m/s üstünde sekmez, delme/hasar yolu. OYUN KURALI: seken parça oyuncunun dayanımının en çok %12'sini alır, küçük parça ve kıvılcım sekince söner; araca tork YAKLAŞIK olarak yok. Test: `arcadeflight` |
| Elle dönüşte hız döngüsü zaman sabiti: PWPF ölü bölgesinin altında kalan hız hatası kalmayacak biçimde I/T'den; RCS tork sınırı sahnede (`rcstorque`) | `Engine/Vehicle/PilotAssist.cpp` (RateLoopTime), `VehicleDynamics.cpp` (RcsTorque) | Wie, *Space Vehicle Dynamics and Control* 2. bs. §7.3 | test: `arcadeflight` |
| Kapsül–kapsül en yakın noktalar | `Engine/Physics/CapsuleContact.cpp` | Ericson, *Real-Time Collision Detection*, 2005, §5.1.9 |
| Dönmeli rijit cisim darbesi (Coulomb sürtünmeli), sızma izdüşümü; ayrılan katların çarpışması (YAKLAŞIK: kapsül çarpışma gövdeleri) | `Engine/Physics/CapsuleContact.cpp`, `Engine/Vehicle/VehicleController.cpp` | Mirtich, *Impulse-based Dynamic Simulation of Rigid Body Systems*, 1996; Baraff, SIGGRAPH 2001 ders notları |
| Saydam yüzey (cam): önçarpımlı karıştırma, uzaktan yakına sıralama; aynasal pay α ile azalmaz, örtme 1 − (1 − α)(1 − F). Tek arayüz, kırılma yok | `Engine/Graphics/Pbr/PbrRenderer.cpp` (`SubmitTransparent`), `PbrShaders.h` | glTF 2.0 §3.9.4 (alphaMode) ve Ek B; *Real-Time Rendering* 4. bs. §5.5, §14.5.2; Porter ve Duff 1984 |
| Kabinde yürüme: dikdörtgen birleşiminde nokta, eksen eksen sınama (duvar boyunca kayma), üstel hız yaklaşımı 1 − e^(−10 dt) | `Engine/Vehicle/CabinWalk.cpp` | Ericson, *Real-Time Collision Detection*, 2005, §5.1 |
| Kabin ışığı renk döngüsü: ton h = t / T + faz, HSV → RGB | `Engine/Effects/CabinLights.h` | Smith, "Color Gamut Transform Pairs", SIGGRAPH 1978 |
| Kabin ekranları: işaretli uzaklıktan örtme α = clamp(½ − d), "over" karıştırma, TrueType tarama | `Runtime/UI/DisplayCanvas.cpp` | *Real-Time Rendering* 4. bs. §15.5; Quilez, "2D distance functions"; stb_truetype |
| Karakter iskeleti: ileri kinematik (kalça → gövde → baş, omuz); kol ve bacak iki kemikli ters kinematik, a = (l₁² − l₂² + d²) / 2d, h = √(l₁² − a²) | `Engine/Animation/Humanoid.cpp` | Parent, *Computer Animation: Algorithms and Techniques*, 3. bs. 2012, §5.2–5.3 |
| Yürüyüş: %60 basma, %40 salınım; basan ayak gövdeye göre −v ile gider (kaymaz), evre alınan yolla ilerler | `Engine/Animation/Humanoid.cpp` | Perry & Burnfield, *Gait Analysis*, 2. bs. 2010, böl. 1 |
| Raketli oyun: süpürülmüş top–raket kesişimi, duvar yansımasını katlayan varış öngörüsü (üçgen dalga), sabit 1/240 s adım, SplitMix64 | `Engine/Gameplay/PaddleGame.cpp` | Ericson 2005, §5.3.1; Steele, Lea & Flood, OOPSLA 2014 |
| Kaya boy dağılımı: kaplanan alan F(>D) = k e^(−q D), q = 1,79 + 0,152 / k; sayı dn/dD = 4 k q e^(−q D) / (π D²); hücre başına Poisson sayısı | `Engine/Physics/RockField.cpp` | Golombek & Rapp 1997, JGR 102, 4117; Knuth, TAOCP cilt 2 §3.4.1 |
| Regolit ayrıntı dokusu: krater sayısı denge dağılımı N(>D) = 0,1 D⁻², yaşla sığlaşan çanak + fBm; eğim haritası merkezi farkla | `Engine/Assets/ProceduralTextures.cpp` ("regolith") | Gault 1970, Radio Science 5; Xiao & Werner 2015, JGR Planets 120; Fassett & Thomson 2014, JGR Planets 119 |
| Yüzey ayrıntısı: N' = normalize(N − (g − N (N·g))), üç düzlemli gradyan, dört ölçek (3 m – 6,6 km döşeme; eğim s ∝ L^(H−1)); tekrar, rastgele kaydırılan üç döşemenin ağırlıklı karışımıyla kırılır | `Engine/Graphics/Pbr/PbrShaders.h` (`SurfaceDetail`) | Blinn 1978; Mikkelsen 2020, JCGT 9:3; Heitz & Neyret 2018; Mikkelsen 2022, JCGT 11:2; Rosenburg ve ark. 2011, JGR 116, E02001 |
| Arkadan bakan kabin kamerası: ışının oda kutusundan çıkışı (dilim yöntemi) | `Engine/Vehicle/CabinWalk.cpp` | Ericson 2005, §5.3.3 |


## Uzaklık ve yükseklik referansları (tek tanım; karışmasın)

| Büyüklük | Tanım | Nerede |
|---|---|---|
| Yörünge yarıçapı r | Cismin **merkezine** uzaklık (Kepler, apsisler, yörünge öğeleri hep merkezden) | `Orbital/Kepler`, `PilotAssist` |
| Yerberi / yeröte yüksekliği (Pe, Ap) | r − a: basık cisimde (Dünya) **ekvator yarıçapı** a = 6 378,137 km (NASA ve NORAD alışkanlığı; NASA'nın "28 × 2 221 km"si bu tanımla); basık olmayan cisimde r − ortalama yarıçap | `PilotAssist`, gösterge "Pe/Ap = r − a" |
| İrtifa (araç, kamera) | **Jeodezik**: WGS 84 elipsoidine normal boyunca yükseklik (enleme göre ±11 km yanıltan ortalama yarıçap kullanılmaz); basık olmayan cisimde ortalama yarıçap üstü | `Math/Geodesy`, `AirData`, `PilotAssist`, işaretler |
| Hava (yoğunluk, basınç) | ABD standart atmosferi, jeodezik yükseklikle | `Physics/StandardAtmosphere` |
| Yerel düşey (ufuk küresi, yönelim açıları) | Elipsoit normali (jeosentrik radyalden 0,19°'ye dek farklı) | `PilotAssist::OrbitSummary::up` |
| Rampa | Elipsoit üstü 15 m (LC-39B, jeodezik 28,6272° K, 80,6208° B; jeosentrik 28,4656°) | `example/AyGorevi/Tools/SceneBuilder/MissionScenes.cpp` |
| Arazi (GEBCO) | Deniz seviyesine (jeoide) göre yükseklik elipsoide eklenir; jeoit farkı (±~100 m) şimdilik yok (yol haritası) | `PlanetRenderer` |
| Giriş arayüzü | r = a + 121,92 km (400 000 ft) | `Scripts/ArtemisII.cpp` |

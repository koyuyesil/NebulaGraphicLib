---
title: Nebula fizik motorunun kaynakları: hangi yöntem hangi kitaptan, ne için
slug: fizik-motoru-kaynaklar
category: Sayısal Yöntemler
excerpt: Yörünge mekaniğinden çarpışma çözümüne, roket itkisinden kenetlenmeye kadar fizik motorundaki yöntemlerin kaynakları ve kullanım yerleri. Yaklaşık yöntemler ve ölçülmüş hatalar da listede.
---

Nebula'nın ilkesi, fizik kurallarına olabildiğince uymak; tam çözüm mümkün olmadığında yaklaşık yöntemi açıkça işaretlemektir. Bu yazı motorun fizik hesaplarının kaynak listesidir. Her maddede önce kaynak, sonra motorda ne için kullanıldığı yazar.

## Yörünge mekaniği

- [1] H. D. Curtis, Orbital Mechanics for Engineering Students, 3. basım, Butterworth-Heinemann, 2014. Ne için: motorun ana yörünge kaynağı. Kepler yayılımı, yörünge öğeleri, iki nokta arasında aktarım (Lambert), iki aracın göreli hareketi (Clohessy–Wiltshire), düzlem değişimi, etki alanı ve yamalı konikler.

- [2] R. H. Battin, An Introduction to the Mathematics and Methods of Astrodynamics, AIAA, 1999. Ne için: buluşma güdümünde kazanılacak hız yöntemi ve Ay çevresinden serbest dönüş rotasının hedeflenmesi.

- [3] Bate, Mueller ve White, Fundamentals of Astrodynamics, Dover, 1971. Ne için: gök cisimlerinin etki alanı ve serbest dönüşün ilk tahmini.

- [4] O. Montenbruck ve E. Gill, Satellite Orbits, Springer. Ne için: Ay ve Güneş'in çekimini hesaba katan N-cisim rota hesabı.

- [5] E. Hairer, S. P. Nørsett ve G. Wanner, Solving Ordinary Differential Equations I, Springer. Ne için: rota planlamada Dormand–Prince 5(4) uyarlamalı adım.

- [6] D. A. Vallado, Fundamentals of Astrodynamics and Applications, 4. basım. Ne için: çerçeve dönüşümleri, havaya göre hız ve aracın Dünya gölgesine girişi.

- [7] H. M. Robbins, An Analytical Study of the Impulsive Approximation, AIAA Journal 4(8), 1966. Ne için: uzun yanmalarda yerçekimi kaybı; gerekirse yanmanın ikiye bölünmesi.

## Gök cisimleri ve çerçeveler

- [8] E. M. Standish, Keplerian Elements for Approximate Positions of the Major Planets, JPL. Ne için: gezegenlerin konumu. Düşük duyarlıklıdır.

- [9] J. Meeus, Astronomical Algorithms, 2. basım, Willmann-Bell, 1998. Ne için: Ay'ın konumu, Dünya ekseninin yalpalaması ve takvim dönüşümü. Ay konumu düşük duyarlıklıdır.

- [10] R. S. Park ve ark., The JPL Planetary and Lunar Ephemerides DE440 and DE441, Astronomical Journal 161, 105, 2021. Ne için: Güneş, Dünya, Ay ve gezegenlerin kütleçekim parametreleri. Konumlar henüz DE440'tan alınmıyor.

- [11] B. A. Archinal ve ark., IAU WGCCRE raporları, Celestial Mechanics and Dynamical Astronomy, 2011 ve 2018. Ne için: gök cisimlerinin dönme ekseni ve dönüş açısı.

- [12] NIMA TR8350.2, World Geodetic System 1984. Ne için: Dünya'nın basık şekli, irtifa ve yerel düşey.

- [13] H. Goldstein, C. Poole ve J. Safko, Classical Mechanics, 3. basım, 2002. Ne için: dönen çerçevede Coriolis, merkezkaç ve Euler ivmeleri; kenetli araçların ortak eylemsizliği.

- [14] CODATA 2018 (E. Tiesinga ve ark., 2021). Ne için: kütleçekim sabiti G.

## Hareketin sayısal çözümü

- [15] L. Verlet, 1967; W. C. Swope ve ark., 1982; E. Hairer, C. Lubich ve G. Wanner, 2003. Ne için: motorun ana integratörü olan hız-Verlet. Uzun yörüngelerde enerjiyi iyi korur.

- [16] Q. Spreiter ve M. Walter, Journal of Computational Physics 152, 1999. Ne için: Coriolis gibi hıza bağlı kuvvetlerde Verlet adımı.

- [17] S. J. Aarseth, Gravitational N-Body Simulations, 2003. Ne için: cisimlerin birbirine çekiminin doğrudan toplanması.

- [18] G. Fiedler, Fix Your Timestep!, 2004. Ne için: kare hızından bağımsız sabit fizik adımı.

- [19] J.-M. Muller ve ark., Handbook of Floating-Point Arithmetic. Ne için: ekran kartında çift duyarlıklı kütleçekim hesabı.

## Çarpışma ve temas

- [20] B. J. Alder ve T. E. Wainwright, 1959; D. C. Rapaport, The Art of Molecular Dynamics Simulation. Ne için: çarpışma anının adım içinde kesin bulunması.

- [21] D. Baraff, Fast Contact Force Computation for Nonpenetrating Rigid Bodies, SIGGRAPH 1994. Ne için: birbirine yaslanan cisimlerde temas kuvvetleri.

- [22] B. Mirtich, Impulse-based Dynamic Simulation of Rigid Body Systems, 1996. Ne için: dönen cisimlerin çarpışması, ayrılan roket katları ve kütle özellikleri.

- [23] C. Ericson, Real-Time Collision Detection, Morgan Kaufmann, 2005. Ne için: ışın, küre, düzlem ve kapsül kesişim testleri.

- [24] E. Catto, Box2D ve GDC 2006 sunumu. Ne için: yalnız "oyun modu"ndaki hızlı ve yaklaşık çarpışma çözücüsü. Görevlerde kullanılmaz.

- [25] R. J. Pike, 1977; T. R. McGetchin, M. Settle ve J. W. Head, 1973. Ne için: Ay kraterlerinin şekli ve çevresine saçılan örtünün kalınlığı.

## Roket, araç ve güdüm

- [26] G. P. Sutton ve O. Biblarz, Rocket Propulsion Elements, 9. basım. Ne için: itki, yakıt akışı, katlı rokette Δv ve dış basınçla değişen itki.

- [27] B. Wie, Space Vehicle Dynamics and Control, 2. basım, AIAA, 2008. Ne için: aracın dönme denklemleri, yönelim denetimi ve iticilerin darbeli çalışması.

- [28] G. Song ve B. N. Agrawal, Journal of Guidance, Control, and Dynamics 24(1), 2001. Ne için: iticilere giden sürekli komutun aç-kapa darbelerine çevrilmesi (PWPF).

- [29] C. L. Lawson ve R. J. Hanson, Solving Least Squares Problems, 1974; M. Bodson, 2002; W. C. Durham, 1993. Ne için: istenen kuvvet ve torkun iticiler arasında paylaştırılması.

- [30] W. E. Wiesel, Spaceflight Dynamics. Ne için: kalkışta yerçekimi dönüşü ve yörüngeye çıkış güdümü.

- [31] H. B. Hablani, M. L. Tapper ve D. J. Dana-Bashian, Journal of Guidance, Control, and Dynamics 25(4), 2002. Ne için: istasyona son yaklaşmada hızın uzaklıkla birlikte azaltılması.

- [32] W. Fehse, Automated Rendezvous and Docking of Spacecraft, Cambridge. Ne için: yaklaşmada kullanılan yerel yörünge çerçevesi.

- [33] International Docking System Standard (IDSS), Revizyon E. Ne için: kenetlenmede izin verilen hız, kayma ve açı. Motordaki sınırlar standarttan daha gevşektir.

- [34] P. C. Hughes, Spacecraft Attitude Dynamics. Ne için: güneş panelleri açılırken gövdenin tepki dönüşü.

## Atmosfer ve aerodinamik

- [35] U.S. Standard Atmosphere 1976, NOAA-S/T 76-1562. Ne için: yükseklikle değişen hava yoğunluğu, basınç ve ses hızı. Rüzgâr yoktur.

- [36] H. J. Allen ve E. W. Perkins, NACA Report 1048, 1951; J. N. Nielsen, Missile Aerodynamics; J. S. Barrowman, 1967. Ne için: ayrılan roket katlarının havada savrulması.

- [37] J. D. Anderson, Modern Compressible Flow, 3. basım; C. K. W. Tam ve H. K. Tanna, 1982. Ne için: egzoz jetinin genişlemesi ve şok elmaslarının aralığı.

## Yaklaşık olduğunu bildiğimiz yerler

- Zaman hızlandırmanın 1000× ve üstü: yol yamalı Kepler yörüngeleriyle ilerler. Üçüncü cisimlerin çekimi bu sırada ihmal edilir ve ekranda "yaklaşık" yazar.

- Gök cisimlerinin çekimi: nokta kütle. Dünya'nın basıklığından gelen J2 etkisi ve Ay'ın kütle yoğunlaşmaları henüz yok.

- Sürükleme: sabit katsayı. Ses hızına ve hücum açısına göre değişim henüz yok.

- Göreli hareket (Clohessy–Wiltshire): hedefin yörüngesi dairesel kabul edilir. Araç yaklaştıkça hata küçülür.

## Ölçülmüş hatalar

- 100 km'lik Ay yörüngesinde iki saat: zaman hızlandırmalı yol ile adım adım çözüm arasındaki fark 4,0 mm.

- Dünya, Ay, Güneş ve bir araçla bir günlük benzetim: işlemci ile ekran kartı arasındaki göreli fark 1,4 × 10⁻¹².

- Ay'ın yörüngesi: 27,32 gün sonunda fizik ile kullandığımız Ay konumu formülü arasında %2,3 fark var. Hedefimiz %0,5'ti ve tutmadı. Nedeni büyük ölçüde düşük duyarlıklı başlangıç verisi; sıradaki iş DE440 verisine geçmek.

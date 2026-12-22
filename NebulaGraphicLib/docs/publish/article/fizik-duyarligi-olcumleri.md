---
title: Nebula'nın fiziği ne kadar doğru? Artemis II'nin gerçek uçuş yoluyla ölçtük
slug: fizik-duyarligi-olcumleri
category: Sayısal Yöntemler
excerpt: JPL DE440 efemerisi, Dünya'nın basıklığı (J2) ve N-cisim zaman hızlandırma eklendi. Her birinin hatası bağımsız bir kaynakla ölçüldü; son sınav, Artemis II'nin itkisiz yayları.
---

Bir uçuş simülasyonunda "gerçekçi" demek kolaydır, hatayı söylemek zordur. Bu yazıda Nebula motorunun yörünge hesabına eklenen üç parçayı ve ölçülen hatalarını veriyoruz.

## Ay nerede?

Motor, Ay'ın yerini kısa bir formülle buluyordu. NASA'nın Horizons hizmetiyle yedi tarihte karşılaştırınca formülün 1 143 km'ye kadar yanıldığını gördük. Yerine JPL'in DE440 efemerisinden (gök cisimlerinin konum çizelgesi) 1968–2040 kesitini koyduk [1, 2]. Yeni fark en çok 3,2 m. Bu kalan, Horizons'ın aynı ailenin öteki çizelgesini (DE441) kullanmasından gelir.

## Dünya küre değil

Dünya'nın ekvatoru şişkindir. Bu şişkinliğin çekime etkisi J2 katsayısıyla yazılır [3, 4]. Etkisi alçak yörüngede büyüktür: Uluslararası Uzay İstasyonu'nun yörünge düzlemi her gün yaklaşık beş derece döner. Motorda ölçülen değer günde −4,952 derece, ders kitabı formülü [5] −4,948 derece. Fark yüzde 0,07.

## Zamanı hızlandırınca yol değişiyor mu?

Uzun süzülüşlerde oyun zamanı bin kat ve üstünde hızlanır. Eskiden bu sırada yalnız en yakın gök cisminin çekimi hesaba katılırdı. Şimdi bütün cisimler ve J2, uyarlamalı adımlı bir yöntemle [6] birlikte çözülür. 420 km yörüngede 24 saat sonra, gerçek zamanlı benzetimle fark 2,7 m.

## Gerçek uçuşla karşılaştırma

NASA, Artemis II'nin uçtuğu yolu yayımladı [7]. Aracın motorunun çalışmadığı aralıklardan başlangıç anları seçtik, konumu ve hızı kayıttan aldık, sonrasını motorumuza hesaplattık. Hiçbir değer uçuşa uydurulmadı.

| Yay | Yeni model | Eski formüller |
| --- | --- | --- |
| Gidiş, 24 saat | 4,5 km | 7,7 km |
| Gidiş (ikinci yay), 24 saat | 7,9 km | 7,0 km |
| Ay'a yaklaşma, 18 saat | 4,9 km | 367 km |
| Ay geçişi içinde, 43 saat | 20 km | 1 346 km |
| Ay'dan ayrılış, 22 saat | 5,6 km | 1 754 km |
| Dönüş, 24 saat | 11 km | 14 km |
| Dönüş (ikinci yay), 24 saat | 14 km | 12 km |
| Girişe yaklaşma, 13 saat | 2,9 km | 2,8 km |

Kazanç Ay yakınında büyüktür. Ay'dan uzakta iki model birbirine yakındır ve bazı yaylarda eskisi az farkla daha iyi çıkar; orada farkı efemeris değil, aşağıdaki küçük itme belirler.

Kalan sapma, saniye karede iki ile beş mikrometrelik bir ivmeye karşılık gelir. Yönü uzayda saatlerce sabit kalıp birden değişir. Kütleçekim hatası böyle davranmaz; bu yüzden kaynağının aracın gaz atımları ve yönelim iticileri olduğunu düşünüyoruz. Bu bir çıkarımdır, NASA verisiyle doğrulanmadı.

## Varsayımlar

- J3 ve daha yüksek kütleçekim terimleri yok; Ay'ın kütleçekimi hâlâ nokta kütle.
- Güneş ışınımı basıncı ve aracın gaz atımları yok.
- Hızlandırma sırasında araçlar birbirini çekmez.
- Uçuş verisi yalnız sınamada kullanılır; oyundaki rota fizikten hesaplanır.

## Kaynaklar

- [1] R. S. Park ve ark., The JPL Planetary and Lunar Ephemerides DE440 and DE441, Astronomical Journal 161, 105, 2021. Ne için: Güneş, Ay ve gezegen konumları.
- [2] [JPL Horizons](https://ssd.jpl.nasa.gov/horizons/). Ne için: konumların bağımsız denetimi.
- [3] O. Montenbruck ve E. Gill, Satellite Orbits, Springer. Ne için: J2 ivmesi.
- [4] IERS Conventions (2010), Teknik Not 36. Ne için: J2 değeri ve başvuru yarıçapı.
- [5] H. D. Curtis, Orbital Mechanics for Engineering Students, 3. basım, 2014. Ne için: yörünge düzleminin dönme hızı.
- [6] E. Hairer, S. P. Nørsett ve G. Wanner, Solving Ordinary Differential Equations I, Springer. Ne için: Dormand–Prince 5(4) uyarlamalı adım.
- [7] [NASA NAIF, Artemis II SPICE arşivi](https://naif.jpl.nasa.gov/pub/naif/pds/pds4/artemis2/artemis2_spice/). Ne için: uçulan yol.

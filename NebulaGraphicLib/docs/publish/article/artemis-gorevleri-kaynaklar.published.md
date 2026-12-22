---
title: Artemis II, Crew-1 ve Apollo 17 simülasyonu: hangi kaynak ne için kullanıldı
slug: artemis-gorevleri-kaynaklar
category: Yörünge Mekaniği
excerpt: Nebula motorundaki görev simülasyonlarının dayandığı NASA, ESA ve CSA belgeleri. Her kaynağın yanında simülasyonda hangi değer ya da davranış için kullanıldığı yazıyor; yayımlanmamış değerler ve varsayımlar ayrıca listelendi.
---

Nebula motorunda üç tarihî görev kuruyoruz: Artemis II, Crew-1 ve Apollo 17. Bu yazı simülasyonun kaynak listesidir. Her maddede önce belge, sonra o belgenin simülasyonda ne için kullanıldığı yer alır.

Temel kural şudur: oyundaki rota fizikle yürütülür. Gerçek uçuş verisi hazır çizgi olarak çizilmez; başlangıç durumunu kurmak ve sonucu karşılaştırmak içindir.

Durum, 22 Aralık 2026: Artemis II'nin altı bölümünden beşi oynanabilir; atmosfere giriş bölümü hazırlanıyor. Crew-1 ve Apollo 17 için şimdilik yalnız olay çizelgeleri var.

## Artemis II: uçuş yolu ve zamanlar

- [A1] NASA/JPL NAIF, Artemis II SPICE arşivi, JSC En İyi Tahmin Yörüngesi (BET), revizyon F. Ne için: gerçek uçuş yolunun referansı. 2 Nisan 01:58 – 10 Nisan 2026 23:53 UTC arası, 30 saniyede bir örneklendi. Kalkış ve atmosfere giriş sonrası bu veride yok. https://naif.jpl.nasa.gov/pub/naif/pds/pds4/artemis2/artemis2_spice/

- [A2] NASA, Artemis II Launch Day Updates, 1 Nisan 2026. Ne için: kalkış, Max Q, yan itici ayrılması, ana motor kesme ve çekirdek kat ayrılması zamanları; güneş panellerinin T+18 dakikada açılmaya başlayıp T+24'te tamamlanması. https://www.nasa.gov/blogs/missions/2026/04/01/live-artemis-ii-launch-day-updates/

- [A3] NASA, Artemis II basın kiti, tırmanma profili. Ne için: kaçış kulesinin atılması ile ICPS yerberi ve yeröte yükseltme yanmalarının zamanları. Bunlar uçuş öncesi plan değerleridir. https://www.nasa.gov/artemis-ii-press-kit

- [A4] NASA, NASA's Artemis II Test Flight: Lessons Learned, IAC-26-111000, 2026. Ne için: kalkış bölümünün hedef yörüngesi, 15,07 × 1.199,2 deniz mili (27,9 × 2.220,9 km). https://ntrs.nasa.gov/api/citations/20260008921/downloads/IAC-26-111000.pdf

- [A5] NASA, Artemis II Flight Day 2. Ne için: Ay'a geçiş yanmasının (TLI) anı ve 5 dakika 49 saniyelik süresi. https://www.nasa.gov/blogs/missions/2026/04/02/artemis-ii-flight-day-2-orion-completes-tli-burn-crew-begins-journey-to-the-moon/

- [A6] NASA, Artemis II Preliminary Lunar Science Report. Ne için: Ay gözlem penceresi, 6.544 km'lik en yakın geçiş ve Güneş tutulması gözleminin zamanları. https://assets.science.nasa.gov/content/dam/science/missions/artemis/artemis-ii-prelimsci-report-/Artemis%20II_Preliminary%20Science%20Report.pdf

- [A7] NASA, Artemis II Flight Day 6. Ne için: Dünya'dan en uzak nokta, 252.756 mil, 6 Nisan 23:02 UTC. https://www.nasa.gov/blogs/missions/2026/04/06/artemis-ii-flight-day-6-crew-wraps-historic-lunar-flyby/

- [A8] NASA, Artemis II Flight Day 10. Ne için: son rota düzeltmesi, servis modülü ayrılması, giriş arayüzü, paraşüt ve suya iniş zamanları. https://www.nasa.gov/blogs/missions/2026/04/10/artemis-ii-flight-day-10-crew-sets-for-final-burn-splashdown/

## SLS roketi

- [B1] NASA, Space Launch System Reference Guide for Artemis II. Ne için: kat kütleleri, itkiler ve ölçüler; RS-25 gaz profili; ana motor kesme zamanı; 185 × 70.000 km'lik yüksek Dünya yörüngesi. https://www.nasa.gov/humans-in-space/space-launch-system/reference-guide/

- [B2] NASA, SLS Solid Rocket Booster bilgi notu, 2024. Ne için: yan iticide lüle yönlendirme sisteminin yeri ve çalışması. https://www.nasa.gov/wp-content/uploads/2024/07/sls-4904-sls-solid-rocket-booster-fact-sheet-jul2024-508.pdf

- [B3] Addona ve ark., Dynamics and Clearance Analysis of SLS Block-1 and Block-1B SRB Separation Event, AAS 25-122. Ne için: yan iticilerin ayrılma sırası, ayrılmadan önce lülelerin sıfır konumuna alınması, ayırma motorlarının itki yönü.

- [B4] NASA NTRS 20120001534. Ne için: yan itici ayırma motorlarının (BSM) itkisi ve 0,8 saniyelik yanma süresi. https://ntrs.nasa.gov/citations/20120001534

- [B5] NASA NTRS 20230001023, Overview of the SLS Core Stage Thrust Vector Control System. Ne için: her RS-25'in iki eyleyiciyle, iki düzlemde yönlendirilmesi. https://ntrs.nasa.gov/citations/20230001023

- [B6] Wall ve ark., NASA NTRS 20230000649. Ne için: çekirdek katın yönlendirmeyi yan iticilerle paylaşması, onlar ayrıldıktan sonra tek denetim kaynağı olması. https://ntrs.nasa.gov/citations/20230000649

- [B7] NASA NTRS 20230001017, Core Stage TVC Systems Engineering Challenges in Reusing Heritage Hardware. Ne için: SLS'nin Uzay Mekiği eyleyicilerini ve yalpa yatağını kullandığının dayanağı. Motor açı sınırlarını bu yüzden Mekik değerlerinden aldık. https://ntrs.nasa.gov/citations/20230001017

- [B8] NASA NTRS 19810002597, Mekik SRB yönlendirme sistemi. Ne için: açı sınırları, RS-25 için ±10,5° ve ±8,5°, yan itici için ±5° ve saniyede 5°. https://ntrs.nasa.gov/citations/19810002597

- [B9] NASA NAS-04-015, 2004. Ne için: B8'deki açı sınırlarının ikinci kaynaktan doğrulanması. https://www.nas.nasa.gov/publications/software/docs/cart3d/pages/publications/nas-04-015.pdf

- [B10] NASA NTRS 19860012108, SSME geniş boğaz lüle çözümlemesi. Ne için: RS-25 egzoz jetinin şekli; genişleme oranı 69,5, yanma odası basıncı 3.010 psia. https://ntrs.nasa.gov/citations/19860012108

- [B11] NASA, Shuttle SRB Overview. Ne için: yan itici lülesinin genişleme oranı (7,72) ve egzoz jeti. https://ibiblio.org/apollo/Shuttle/Reference/SRB%20Overview.pdf

- [B12] Kanada Uzay Ajansı, 3D printing: model of the SLS rocket, Credit: NASA. Ne için: roketin 3B modeli. Kalkış sahnesindeki katlara bölündü ve 98,1 metreye ölçeklendi. https://www.asc-csa.gc.ca/eng/multimedia/search/image/19825

## Orion uzay aracı

- [C1] NASA, Orion Reference Guide. Ne için: kapsülün ölçüleri (taban çapı 5,02 m, yükseklik 3,3 m), kuru kütle ve yakıt.

- [C2] NASA, Orion by the Numbers, 2026. Ne için: 7.711 kg'lık kaçış kulesi, 24 servis modülü iticisi, 8 yardımcı itici ve ana motorun 6.000 lbf itkisi. https://www.nasa.gov/wp-content/uploads/2026/01/orion-by-the-numbers-2026b.pdf

- [C3] NASA NTRS 20170009574, Orion European Service Module. Ne için: 24 iticinin altı kümeye dağılımı ve güneş paneli eklemlerinin açıları. https://ntrs.nasa.gov/citations/20170009574

- [C4] NASA NTRS 20180004488, IAC-17-C4.4.3. Ne için: itici kümelerindeki lülelerin yönü (Şekil 6). https://ntrs.nasa.gov/citations/20180004488

- [C5] Richardson ve ark., Artemis I Orion Orbit Control System Performance, AAS, 2024. Ne için: süzülüşte kuyruğun Güneş'e dönük tutulması, saniyede 0,5° dönüş hızı ve yönelim ölü bantları (yuvarlanma 6°, yunuslama 2°, sapma 4°).

- [C6] NASA, Artemis I Flight Day 14. Ne için: Orion'un neden kuyruğu Güneş'e dönük uçtuğu ve 20°'lik sapma sınırı. https://www.nasa.gov/blogs/missions/2022/11/29/artemis-i-i-flight-day-14-deep-space-testing-continues/

- [C7] ESA Orion blogu, Artemis II solar wings, 2025. Ne için: dört kanatlı güneş paneli düzeni. https://blogs.esa.int/orion/2025/03/10/artemis-ii-solar-wings/

- [C8] Kanada Uzay Ajansı, 3D printing: model of the Orion spacecraft, Credit: NASA. Ne için: mürettebat modülünün 3B modeli. https://www.asc-csa.gc.ca/eng/multimedia/search/image/19824

- [C9] AIAA 2010-8062, Orion Entry Display Feeder. Ne için: ana uçuş ekranının düzeni, hata iğneleri ve ivme uyarı sınırları. https://engineering.purdue.edu/~mjgrant/orion-entry-display-feeder.pdf

- [C10] Tigges ve ark., Orion Capsule Handling Qualities for Atmospheric Entry, NTRS 20110013203. Ne için: kokpitteki üç ekran birimi ve yön hatası göstergesi. https://ntrs.nasa.gov/citations/20110013203

## Crew-1

Aşağıdaki kaynaklar şimdilik yalnız olay çizelgesi içindir. Dragon'un kesintisiz yörünge verisi elimizde yok.

- [D1] NASA, Crew-1 Launch Timeline. Ne için: Falcon 9'un kalkış, Max Q, motor kesme ve ayrılma zamanları. https://www.nasa.gov/wp-content/uploads/2021/05/crew-1_timeline_nov15.pdf

- [D2] NASA Commercial Crew blogu, Kasım 2020. Ne için: Resilience'ın istasyona kenetlenme anı, 17 Kasım 2020 04:01 UTC. https://www.nasa.gov/blogs/commercialcrew/2020/11/

- [D3] NASA, Crew-1 Undocking to Splashdown Timeline. Ne için: ayrılma, yörüngeden çıkış yanması, paraşütler ve denize iniş zamanları. https://www.nasa.gov/wp-content/uploads/2021/05/crew-1_undocking_to_splashdown_timeline.pdf

## Apollo 17

- [E1] NASA, Apollo by the Numbers, SP-4029, Apollo 17 Timeline. Ne için: kalkıştan Pasifik'e inişe kadar bütün olay zamanları. https://www.nasa.gov/wp-content/uploads/static/history/SP-4029/Apollo_17i_Timeline.htm

- [E2] NASA NSSDC, Apollo 17 Mission Facts. Ne için: görev bilgilerinin kaynağı. https://nssdc.gsfc.nasa.gov/planetary/lunar/apollo17info.html

- [E3] NASA 3D Resources, Saturn V ve Apollo Lunar Module. Ne için: kullanılması planlanan 3B modeller; henüz projeye eklenmedi. https://science.nasa.gov/3d-resources/saturn-v/

## Dünya, Ay ve gökyüzü verileri

- [F1] NASA Goddard SVS, CGI Moon Kit (SVS 4720); LRO LOLA ve LROC. Ne için: Ay'ın yükseklikleri ve yüzey rengi. https://svs.gsfc.nasa.gov/4720

- [F2] NASA Earth Observatory, Blue Marble: Next Generation; GEBCO. Ne için: Dünya'nın yüzey rengi ve kara yükseklikleri. https://science.nasa.gov/earth/earth-observatory/blue-marble-next-generation/

- [F3] USGS The National Map, Orthoimagery. Ne için: Kennedy Uzay Merkezi çevresinin ayrıntılı görüntüsü. https://basemap.nationalmap.gov/arcgis/rest/services/USGSImageryOnly/MapServer

- [F4] NASA Earth Observatory, Black Marble 2016. Ne için: Dünya'nın gece ışıkları. https://science.nasa.gov/earth/earth-observatory/earth-at-night/maps/

- [F5] Hoffleit ve Warren, Yale Bright Star Catalogue, 5. basım, 1991. Ne için: parlak yıldızların konumu, parlaklığı ve rengi.

- [F6] NASA Goddard SVS, Deep Star Maps 2020 (SVS 4851); Gaia DR2, ESA/Gaia/DPAC. Ne için: Samanyolu ve sönük yıldızlar. https://svs.gsfc.nasa.gov/4851

## Yayımlanmamış değerler ve varsayımlarımız

Aşağıdakiler için birincil kaynakta kesin sayı bulamadık. Simülasyonda bir tasarım değeri ya da yakın değer kullanılıyor.

- Atmosfere giriş açısı: NASA açıklamadı. −6,0° aldık; bu değer Apollo dönüş koridorunun içindedir.

- RS-25 motorlarının SLS üzerindeki açı sınırı: B7'ye dayanarak Uzay Mekiği değerleri kullanıldı.

- Yan iticinin itki eğrisi: gerçek eğri yerine, yanan yakıtla doğrusal azalan itki kullanıldı. Kalkış itkisi ve yanma süresi kaynaklarla uyumludur.

- ICPS, kaçış kulesi ve kaplamaların bazı kütleleri: yaklaşık değerdir.

- Roketin hava sürüklemesi: sabit katsayı, C_D = 0,5. Ses hızına göre değişim henüz modellenmedi.

- Güneş panellerinin kütlesi ve dönme hızı: varsayımdır.

# Tarihsel görev paketleri

Bu klasör, mevcut Ay görevi bölümlerinden bağımsız üç tarihsel görev dizisinin kaynaklı tanımlarını içerir:

1. `Apollo17/mission.json` — Apollo 17, 7–19 Aralık 1972.
2. `Crew1/mission.json` — SpaceX Crew-1, ISS'e gidiş ve 2 Mayıs 2021 dönüşü.
3. `ArtemisII/mission.json` — Artemis II, 1–11 Nisan 2026.

Her görev, gerçek UTC olay zamanlarına göre altı bölüme ayrılır. Her bölümde amaç, görev adımları ve kaynakta kayıtlı olaylar bulunur. `NebulaMission 1` şeması `mission.schema.json` içindedir; veri kontrolü `../tools/validate_mission_packages.py` ile yapılır.

## Efemeris doğruluğu

- Apollo 17 ve Crew-1 paketlerinde bu depoda tam uçuş yörüngesi efemerisi bulunmuyor. Bu paketler, doğrulanmış olay zaman çizelgesidir; kesintisiz konum/hız verisi veya görsel rota iddiasında bulunmaz.
- Artemis II paketinde NASA/JPL NAIF BET revizyon F SPK verisinden üretilmiş mevcut CSV kullanılır. Kapsamı `2026-04-02T01:58:21.397Z`–`2026-04-10T23:53:24.643Z` aralığıdır. Fırlatma öncesi/ilk uçuş kısmı ve atmosfer arayüzü sonrası dönüş verisi bu CSV'de yoktur; bölüm olayları NASA'nın görev raporuyla tamamlanır. CSV'deki kapsama boşlukları ayrı segmentler olarak korunur.
- Efemeris CSV'sinin `path` değeri uygulamanın içerik köküne göre verilir. Misyon manifestoları şimdilik görev verisidir; `game.json`/oyun menüsü tarafından yüklenmiyor ve çalıştırılabilir sahne yerine geçmiyor.

## Modeller

Manifestolar mevcut model varlıklarını ve doğrulanmış model kaynaklarını listeler. Bir model satırında `file` boşsa model henüz projeye eklenmemiştir. NASA'nın sağladığı model bağlantıları ve Space Radar'ın yayımlanmış ölçüler/fotoğraflardan ürettiği Crew Dragon/Falcon 9 modelleri kaynak olarak belirtilmiştir. Sahneye bağlama ve model dosyalarını projeye alma sonraki görevdir; burada boş bir model ya da sahte yörünge üretilmez.

## Sonraki çalıştırma adımı

Bu paketleri oynanabilir hale getirmek için manifestoyu okuyup `game.json` bölümlerine bağlayan bir yükleyici, her görev bölümüne tarih uyumlu sahne başlangıç koşulları ve eksik görev yörüngeleri için kaynak veri gerekir. Bunlar yapılırken mevcut altı Ay görevi seviyesi korunmalıdır.

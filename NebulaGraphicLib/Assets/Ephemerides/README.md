# Efemeris dosyaları

- `de440_1968_2040.neph`: JPL DE440 gezegen ve Ay efemerisinin 1968–2040 kesiti; katsayılar değiştirilmeden kopyalanmıştır.
  Kaynak: <https://ssd.jpl.nasa.gov/ftp/eph/planets/bsp/de440s.bsp> (NASA/JPL). Park, Folkner, Williams & Boggs 2021,
  *The JPL Planetary and Lunar Ephemerides DE440 and DE441*, AJ 161, 105. Yeniden üretmek için:
  `python tools/build_ephemeris.py <de440s.bsp>`.
- `ArtemisII/`: Artemis II'nin gerçek uçuş yolu; yalnız testlerde kullanılır, ayrıntı kendi README dosyasında.

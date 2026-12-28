# Harita başarım raporu

Üreten: `extras/tools/harita_basarim.py`. 1280×720, GPU hedefi 16.7 ms. Son ölçüm: 2026-12-28.

## NVIDIA GeForce GTX 950M | D3D11 FL 11_0

| Harita | Bakış | GPU ms | CPU ms | Çizim | Bin üçgen | Kesit | Elenen/öğe | En pahalı üç kalem | Durum |
|---|---|---|---|---|---|---|---|---|---|
| ArtemisII/AyYakinGecisi | T+60 s | 2.9 | 0.4 | 24 | 87 | 1 | 23/31 | model/orion_artemis.glb 1.7, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/AyYakinGecisi | açılış | 4.3 | 0.8 | 64 | 88 | 5 | 23/31 | model/orion_artemis.glb 1.8, çizim/Rocket Plume 1.0, ekran/Composite + Tonemap 0.4 | iyi |
| ArtemisII/AyYakinGecisi | aşağı | 2.7 | 0.3 | 24 | 87 | 5 | 23/31 | model/orion_artemis.glb 1.5, ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.2 | iyi |
| ArtemisII/AyYakinGecisi | ufuk | 2.9 | 0.2 | 24 | 87 | 5 | 23/31 | model/orion_artemis.glb 1.7, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/AyYakinGecisi | yakın Ay | 11.8 | 1.0 | 171 | 375 | 3 | 31/186 | arazi/Ay 10.7, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/AyYakinGecisi | yakın Dünya | 5.9 | 0.6 | 139 | 302 | 3 | 31/154 | arazi/Dünya 4.8, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/AyaGecis | T+60 s | 7.5 | 0.9 | 169 | 419 | 5 | 23/175 | arazi/Dünya 4.5, model/orion_artemis.glb 1.9, ekran/Composite + Tonemap 0.4 | iyi |
| ArtemisII/AyaGecis | açılış | 5.2 | 1.2 | 117 | 299 | 5 | 23/123 | arazi/Dünya 2.2, model/orion_artemis.glb 1.8, ekran/Composite + Tonemap 0.4 | iyi |
| ArtemisII/AyaGecis | aşağı | 2.8 | 0.3 | 24 | 87 | 4 | 23/31 | model/orion_artemis.glb 1.6, ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.2 | iyi |
| ArtemisII/AyaGecis | ufuk | 3.0 | 0.3 | 24 | 87 | 5 | 23/31 | model/orion_artemis.glb 1.8, ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.2 | iyi |
| ArtemisII/AyaGecis | yakın Ay | 13.2 | 0.9 | 166 | 364 | 3 | 31/181 | arazi/Ay 12.1, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/AyaGecis | yakın Dünya | 6.3 | 0.7 | 147 | 370 | 3 | 23/154 | arazi/Dünya 5.1, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/Donus | T+60 s | 1.5 | 0.6 | 22 | 30 | 5 | 24/34 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, model/Cone 0.2 | iyi |
| ArtemisII/Donus | açılış | 1.5 | 0.7 | 22 | 30 | 5 | 24/34 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, model/Cone 0.2 | iyi |
| ArtemisII/Donus | aşağı | 1.6 | 0.3 | 17 | 18 | 1 | 24/29 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.2, model/Cone 0.2 | iyi |
| ArtemisII/Donus | ufuk | 1.5 | 0.4 | 18 | 18 | 4 | 23/29 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, model/Cone 0.2 | iyi |
| ArtemisII/Donus | yakın Ay | 12.8 | 1.1 | 167 | 366 | 1 | 29/180 | arazi/Ay 11.7, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/Donus | yakın Dünya | 5.9 | 0.6 | 139 | 302 | 2 | 29/152 | arazi/Dünya 4.8, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/Kalkis | açılış | 6.4 | 4.8 | 276 | 1163 | 3 | 29/751 | arazi/Dünya 3.4, model/SLS_cekirdek.glb 0.7, ekran/Composite + Tonemap 0.4 | iyi; arazi yüklemesi sürüyordu |
| ArtemisII/Kalkis | T+60 s | 8.8 | 5.3 | 744 | 2272 | 3 | 29/742 | arazi/Dünya 5.9, model/SLS_cekirdek.glb 0.7, ekran/Atmosphere Sky (HLSL) 0.4 | **gerileme:** GPU 6.7 → 8.8 ms (arazi/Dünya +2.2, ekran/Atmosphere Sky (HLSL) +0.1) |
| ArtemisII/Kalkis | ufuk | 9.1 | 5.7 | 779 | 2365 | 5 | 29/772 | arazi/Dünya 6.0, model/SLS_cekirdek.glb 0.7, ekran/Atmosphere Sky (HLSL) 0.5 | **gerileme:** GPU 6.8 → 9.1 ms (arazi/Dünya +2.4, ekran/Atmosphere Sky (HLSL) +0.1) |
| ArtemisII/Kalkis | aşağı | 7.7 | 3.8 | 188 | 987 | 2 | 29/210 | arazi/Dünya 5.0, model/SLS_cekirdek.glb 0.8, ekran/Composite + Tonemap 0.4 | iyi |
| ArtemisII/Kalkis | yakın Dünya | 6.6 | 4.0 | 142 | 325 | 3 | 96/218 | arazi/Dünya 5.0, ekran/Atmosphere Sky (HLSL) 0.5, ekran/Composite + Tonemap 0.4 | iyi |
| ArtemisII/Kalkis | yakın Ay | 13.5 | 4.0 | 170 | 390 | 3 | 96/246 | arazi/Ay 12.0, ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3 | iyi |
| GunesSistemi | T+60 s | 0.8 | 0.3 | 15 | 23 | 1 | 29/30 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, çizim/Sky Background (HLSL) 0.1 | iyi |
| GunesSistemi | açılış | 0.9 | 0.4 | 15 | 23 | 1 | 29/30 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, çizim/Sky Background (HLSL) 0.1 | iyi |
| GunesSistemi | aşağı | 0.9 | 0.2 | 15 | 23 | 1 | 29/30 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, çizim/Sky Background (HLSL) 0.1 | iyi |
| GunesSistemi | ufuk | 0.8 | 0.2 | 15 | 23 | 1 | 29/30 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, çizim/Sky Background (HLSL) 0.1 | iyi |
| IssSavunma/Devriye | T+60 s | 4.1 | 1.9 | 294 | 743 | 5 | 40/329 | arazi/Dünya 1.9, ekran/Composite + Tonemap 0.4, model/ISS.glb 0.4 | iyi |
| IssSavunma/Devriye | açılış | 4.6 | 2.1 | 303 | 761 | 5 | 35/332 | arazi/Dünya 2.3, ekran/Composite + Tonemap 0.4, model/ISS.glb 0.4 | iyi |
| IssSavunma/Devriye | aşağı | 8.3 | 1.4 | 293 | 592 | 5 | 94/387 | arazi/Dünya 6.7, ekran/Composite + Tonemap 0.4, model/muhafiz.glb 0.3 | iyi |
| IssSavunma/Devriye | ufuk | 3.9 | 1.7 | 290 | 728 | 5 | 34/324 | arazi/Dünya 1.7, model/ISS.glb 0.4, ekran/Composite + Tonemap 0.4 | iyi |
| IssSavunma/Devriye | yakın Dünya | 7.7 | 1.0 | 144 | 313 | 3 | 244/372 | arazi/Dünya 6.6, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| IssSavunma/IssSavunma | T+60 s | 4.1 | 1.6 | 294 | 743 | 5 | 61/350 | arazi/Dünya 1.9, ekran/Composite + Tonemap 0.4, model/ISS.glb 0.4 | iyi |
| IssSavunma/IssSavunma | açılış | 4.5 | 1.6 | 302 | 761 | 5 | 35/332 | arazi/Dünya 2.3, ekran/Composite + Tonemap 0.4, model/ISS.glb 0.4 | iyi |
| IssSavunma/IssSavunma | aşağı | 8.2 | 1.3 | 293 | 592 | 5 | 110/408 | arazi/Dünya 6.7, ekran/Composite + Tonemap 0.4, model/muhafiz.glb 0.3 | iyi |
| IssSavunma/IssSavunma | ufuk | 3.9 | 1.5 | 290 | 728 | 5 | 55/345 | arazi/Dünya 1.7, model/ISS.glb 0.4, ekran/Composite + Tonemap 0.4 | iyi |
| IssSavunma/IssSavunma | yakın Dünya | 7.7 | 1.1 | 144 | 313 | 3 | 265/393 | arazi/Dünya 6.6, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| IssSavunma/SonsuzNobet | T+60 s | 4.0 | 1.6 | 294 | 743 | 5 | 53/342 | arazi/Dünya 1.9, ekran/Composite + Tonemap 0.4, model/ISS.glb 0.4 | iyi |
| IssSavunma/SonsuzNobet | açılış | 4.6 | 1.7 | 303 | 761 | 5 | 35/332 | arazi/Dünya 2.3, ekran/Composite + Tonemap 0.4, model/ISS.glb 0.3 | iyi |
| IssSavunma/SonsuzNobet | aşağı | 8.4 | 1.2 | 293 | 592 | 5 | 102/400 | arazi/Dünya 6.7, ekran/Composite + Tonemap 0.4, model/muhafiz.glb 0.3 | iyi |
| IssSavunma/SonsuzNobet | ufuk | 3.9 | 1.1 | 290 | 728 | 5 | 47/337 | arazi/Dünya 1.7, model/ISS.glb 0.4, ekran/Composite + Tonemap 0.4 | iyi |
| IssSavunma/SonsuzNobet | yakın Dünya | 7.7 | 1.1 | 144 | 313 | 3 | 257/385 | arazi/Dünya 6.6, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Ornekler/IkiCisim | T+60 s | 0.7 | 0.2 | 12 | 0 | 1 | 0/2 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/IkiCisim | açılış | 0.7 | 0.2 | 12 | 0 | 1 | 0/2 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/IkiCisim | aşağı | 0.7 | 0.2 | 12 | 0 | 1 | 0/2 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/IkiCisim | ufuk | 0.7 | 0.1 | 12 | 0 | 1 | 0/2 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/SekizFiguru | T+60 s | 0.7 | 0.2 | 12 | 0 | 1 | 0/3 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/SekizFiguru | açılış | 0.7 | 0.3 | 12 | 0 | 1 | 0/3 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/SekizFiguru | aşağı | 0.7 | 0.2 | 12 | 0 | 1 | 2/3 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/SekizFiguru | ufuk | 0.7 | 0.2 | 12 | 0 | 1 | 0/3 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Test/GokyuzuDogrulama | T+60 s | 1.3 | 0.3 | 22 | 32 | 2 | 25/31 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/GokyuzuDogrulama | açılış | 1.3 | 0.3 | 22 | 32 | 2 | 25/31 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/GokyuzuDogrulama | aşağı | 1.3 | 0.2 | 22 | 32 | 2 | 25/31 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/GokyuzuDogrulama | ufuk | 1.3 | 0.2 | 22 | 32 | 2 | 25/31 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/GokyuzuDogrulama | yakın Dünya | 5.8 | 0.5 | 147 | 320 | 3 | 25/156 | arazi/Dünya 4.7, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/KenetlenmeTesti | T+60 s | 1.6 | 1.4 | 142 | 163 | 5 | 171/185 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, model/ay_modulu.glb 0.2 | iyi |
| Test/KenetlenmeTesti | açılış | 1.7 | 1.7 | 35 | 93 | 5 | 171/185 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, model/ay_modulu.glb 0.2 | iyi |
| Test/KenetlenmeTesti | aşağı | 10.0 | 0.9 | 147 | 303 | 4 | 179/306 | arazi/Ay 8.7, ekran/Composite + Tonemap 0.4, model/ay_modulu.glb 0.4 | iyi |
| Test/KenetlenmeTesti | ufuk | 1.5 | 0.6 | 134 | 94 | 5 | 179/185 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, model/ay_modulu.glb 0.2 | iyi |
| Test/KenetlenmeTesti | yakın Ay | 11.5 | 1.4 | 405 | 732 | 3 | 185/324 | arazi/Ay 10.2, ekran/Composite + Tonemap 0.4, gölge/harita 0.4 | iyi |
| Test/OrionBulusma | T+60 s | 1.9 | 1.3 | 259 | 534 | 2 | 23/191 | ekran/Composite + Tonemap 0.4, model/ISS.glb 0.3, ekran/Atmosphere Sky (HLSL) 0.3 | iyi |
| Test/OrionBulusma | açılış | 2.2 | 1.3 | 259 | 534 | 2 | 23/191 | model/ISS.glb 0.4, ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.4 | iyi |
| Test/OrionBulusma | aşağı | 1.9 | 0.7 | 259 | 534 | 2 | 23/191 | ekran/Composite + Tonemap 0.4, model/ISS.glb 0.3, ekran/Atmosphere Sky (HLSL) 0.3 | iyi |
| Test/OrionBulusma | ufuk | 2.1 | 0.8 | 259 | 534 | 3 | 23/191 | ekran/Composite + Tonemap 0.4, model/ISS.glb 0.3, ekran/Atmosphere Sky (HLSL) 0.3 | iyi |
| Test/OrionBulusma | yakın Ay | 11.2 | 1.4 | 404 | 732 | 3 | 185/324 | arazi/Ay 10.1, ekran/Composite + Tonemap 0.4, gölge/harita 0.4 | iyi |
| Test/SavasModelleri | T+60 s | 4.3 | 1.3 | 265 | 813 | 5 | 38/287 | arazi/Dünya 1.3, model/muhafiz.glb 1.3, ekran/Composite + Tonemap 0.4 | iyi |
| Test/SavasModelleri | açılış | 4.6 | 2.6 | 168 | 587 | 5 | 38/320 | arazi/Dünya 1.7, model/muhafiz.glb 1.3, ekran/Composite + Tonemap 0.4 | iyi; arazi yüklemesi sürüyordu |
| Test/SavasModelleri | aşağı | 6.4 | 0.6 | 106 | 266 | 5 | 67/157 | arazi/Dünya 3.7, model/muhafiz.glb 1.6, ekran/Composite + Tonemap 0.4 | iyi |
| Test/SavasModelleri | ufuk | 2.7 | 0.4 | 57 | 153 | 5 | 67/108 | model/muhafiz.glb 1.4, ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3 | iyi |
| Test/SavasModelleri | yakın Dünya | 6.3 | 0.8 | 139 | 302 | 3 | 108/231 | arazi/Dünya 5.2, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/Yorunge | açılış | 8.0 | 2.1 | 484 | 1062 | 3 | 29/496 | arazi/Dünya 5.8, model/orion_govde.glb 0.6, ekran/Composite + Tonemap 0.4 | **gerileme:** GPU 5.6 → 8.0 ms (arazi/Dünya +2.7) |
| Test/Yorunge | T+60 s | 6.4 | 2.1 | 432 | 944 | 3 | 29/445 | arazi/Dünya 4.3, model/orion_govde.glb 0.6, ekran/Composite + Tonemap 0.4 | **gerileme:** GPU 5.7 → 6.4 ms (arazi/Dünya +1.0) |
| Test/Yorunge | ufuk | 7.1 | 1.2 | 368 | 795 | 5 | 29/380 | arazi/Dünya 5.1, model/orion_govde.glb 0.6, ekran/Composite + Tonemap 0.4 | **gerileme:** GPU 5.6 → 7.1 ms (arazi/Dünya +1.8) |
| Test/Yorunge | aşağı | 6.2 | 0.7 | 148 | 290 | 3 | 29/161 | arazi/Dünya 4.4, model/orion_govde.glb 0.6, ekran/Composite + Tonemap 0.4 | iyi |
| Test/Yorunge | yakın Dünya | 6.1 | 0.7 | 139 | 302 | 3 | 73/196 | arazi/Dünya 5.0, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/Yorunge | yakın Ay | 13.0 | 1.0 | 166 | 364 | 3 | 73/223 | arazi/Ay 11.9, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |

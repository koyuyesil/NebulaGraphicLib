# Harita başarım raporu

Üreten: `extras/tools/harita_basarim.py`. 1280×720, GPU hedefi 16.7 ms. Son ölçüm: 2026-12-27.

## NVIDIA GeForce GTX 950M | D3D11 FL 11_0

| Harita | Bakış | GPU ms | CPU ms | Çizim | Bin üçgen | Kesit | Elenen/öğe | En pahalı üç kalem | Durum |
|---|---|---|---|---|---|---|---|---|---|
| ArtemisII/AyYakinGecisi | T+60 s | 2.8 | 0.6 | 24 | 87 | 1 | 23/31 | model/orion_artemis.glb 1.6, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/AyYakinGecisi | açılış | 4.0 | 0.7 | 64 | 88 | 5 | 23/31 | model/orion_artemis.glb 1.6, çizim/Rocket Plume 0.9, ekran/Composite + Tonemap 0.4 | iyi |
| ArtemisII/AyYakinGecisi | aşağı | 2.6 | 0.4 | 24 | 87 | 5 | 23/31 | model/orion_artemis.glb 1.4, ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.2 | iyi |
| ArtemisII/AyYakinGecisi | ufuk | 2.8 | 0.4 | 24 | 87 | 5 | 23/31 | model/orion_artemis.glb 1.6, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/AyYakinGecisi | yakın Ay | 12.0 | 0.7 | 171 | 375 | 3 | 31/186 | arazi/Ay 10.8, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/AyYakinGecisi | yakın Dünya | 15.5 | 0.9 | 140 | 302 | 3 | 31/154 | arazi/Dünya 14.3, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/AyaGecis | T+60 s | 15.4 | 1.1 | 169 | 419 | 5 | 23/175 | arazi/Dünya 12.4, model/orion_artemis.glb 1.8, ekran/Composite + Tonemap 0.4 | iyi |
| ArtemisII/AyaGecis | açılış | 9.4 | 1.1 | 117 | 299 | 5 | 23/123 | arazi/Dünya 6.6, model/orion_artemis.glb 1.7, ekran/Composite + Tonemap 0.4 | iyi |
| ArtemisII/AyaGecis | aşağı | 2.7 | 0.4 | 24 | 87 | 4 | 23/31 | model/orion_artemis.glb 1.5, ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.2 | iyi |
| ArtemisII/AyaGecis | ufuk | 3.0 | 0.4 | 24 | 87 | 5 | 23/31 | model/orion_artemis.glb 1.8, ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.2 | iyi |
| ArtemisII/AyaGecis | yakın Ay | 13.0 | 1.3 | 166 | 364 | 3 | 31/181 | arazi/Ay 11.9, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/AyaGecis | yakın Dünya | 13.5 | 0.9 | 148 | 370 | 3 | 23/154 | arazi/Dünya 12.3, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/Donus | T+60 s | 1.5 | 0.6 | 22 | 30 | 5 | 24/34 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/Donus | açılış | 1.5 | 0.8 | 22 | 30 | 5 | 24/34 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/Donus | aşağı | 1.5 | 0.4 | 17 | 18 | 1 | 24/29 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.2, model/Cone 0.2 | iyi |
| ArtemisII/Donus | ufuk | 1.5 | 0.4 | 17 | 18 | 4 | 23/29 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/Donus | yakın Ay | 12.6 | 1.1 | 167 | 366 | 1 | 29/180 | arazi/Ay 11.5, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/Donus | yakın Dünya | 15.5 | 0.9 | 140 | 302 | 2 | 29/152 | arazi/Dünya 14.3, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| ArtemisII/Kalkis | T+60 s | 20.9 | 5.1 | 749 | 2273 | 3 | 29/742 | arazi/Dünya 13.9, ekran/Atmosphere Sky (HLSL) 3.9, model/SLS_cekirdek.glb 0.9 | hedefin üstünde |
| ArtemisII/Kalkis | açılış | 18.2 | 5.3 | 323 | 1262 | 3 | 29/636 | arazi/Dünya 12.1, ekran/Atmosphere Sky (HLSL) 3.0, model/SLS_cekirdek.glb 0.9 | hedefin üstünde; arazi yüklemesi sürüyordu |
| ArtemisII/Kalkis | aşağı | 18.3 | 3.8 | 190 | 987 | 2 | 29/210 | arazi/Dünya 14.6, model/SLS_cekirdek.glb 1.2, model/SLS_SRB_sag.glb 0.4 | hedefin üstünde |
| ArtemisII/Kalkis | ufuk | 21.4 | 5.3 | 784 | 2366 | 5 | 29/772 | arazi/Dünya 13.6, ekran/Atmosphere Sky (HLSL) 4.4, model/SLS_cekirdek.glb 1.0 | hedefin üstünde |
| ArtemisII/Kalkis | yakın Ay | 13.4 | 3.5 | 170 | 390 | 3 | 96/246 | arazi/Ay 11.9, ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3 | iyi |
| ArtemisII/Kalkis | yakın Dünya | 17.5 | 4.0 | 142 | 325 | 3 | 96/218 | arazi/Dünya 12.6, ekran/Atmosphere Sky (HLSL) 3.7, ekran/Composite + Tonemap 0.4 | hedefin üstünde |
| GunesSistemi | T+60 s | 0.8 | 0.2 | 15 | 23 | 1 | 29/30 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, çizim/Sky Background (HLSL) 0.1 | iyi |
| GunesSistemi | açılış | 0.9 | 0.2 | 15 | 23 | 1 | 29/30 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, çizim/Sky Background (HLSL) 0.1 | iyi |
| GunesSistemi | aşağı | 0.8 | 0.1 | 15 | 23 | 1 | 29/30 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, çizim/Sky Background (HLSL) 0.1 | iyi |
| GunesSistemi | ufuk | 0.8 | 0.1 | 15 | 23 | 1 | 29/30 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, çizim/Sky Background (HLSL) 0.1 | iyi |
| IssSavunma/Devriye | T+60 s | 6.9 | 1.5 | 294 | 743 | 5 | 40/329 | arazi/Dünya 4.6, ekran/Atmosphere Sky (HLSL) 0.5, ekran/Composite + Tonemap 0.4 | iyi |
| IssSavunma/Devriye | açılış | 8.1 | 1.6 | 303 | 761 | 5 | 35/332 | arazi/Dünya 5.5, ekran/Atmosphere Sky (HLSL) 0.5, ekran/Composite + Tonemap 0.4 | iyi |
| IssSavunma/Devriye | aşağı | 17.7 | 1.8 | 293 | 592 | 5 | 94/387 | arazi/Dünya 16.0, ekran/Composite + Tonemap 0.4, model/muhafiz.glb 0.2 | hedefin üstünde |
| IssSavunma/Devriye | ufuk | 6.4 | 1.0 | 290 | 728 | 5 | 34/324 | arazi/Dünya 4.0, ekran/Atmosphere Sky (HLSL) 0.6, model/ISS.glb 0.4 | iyi |
| IssSavunma/Devriye | yakın Dünya | 17.7 | 1.8 | 144 | 313 | 3 | 244/372 | arazi/Dünya 16.6, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | hedefin üstünde |
| IssSavunma/IssSavunma | T+60 s | 6.9 | 1.7 | 294 | 743 | 5 | 61/350 | arazi/Dünya 4.6, ekran/Atmosphere Sky (HLSL) 0.5, ekran/Composite + Tonemap 0.4 | iyi |
| IssSavunma/IssSavunma | açılış | 8.0 | 1.8 | 303 | 761 | 5 | 35/332 | arazi/Dünya 5.5, ekran/Atmosphere Sky (HLSL) 0.5, ekran/Composite + Tonemap 0.4 | iyi |
| IssSavunma/IssSavunma | aşağı | 17.6 | 2.6 | 293 | 592 | 5 | 110/408 | arazi/Dünya 16.0, ekran/Composite + Tonemap 0.4, model/muhafiz.glb 0.2 | hedefin üstünde |
| IssSavunma/IssSavunma | ufuk | 6.6 | 1.2 | 290 | 728 | 5 | 55/345 | arazi/Dünya 4.0, ekran/Atmosphere Sky (HLSL) 0.5, model/ISS.glb 0.4 | iyi |
| IssSavunma/IssSavunma | yakın Dünya | 17.6 | 2.2 | 144 | 313 | 3 | 265/393 | arazi/Dünya 16.6, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | hedefin üstünde |
| IssSavunma/SonsuzNobet | T+60 s | 6.9 | 1.6 | 294 | 743 | 5 | 53/342 | arazi/Dünya 4.6, ekran/Atmosphere Sky (HLSL) 0.5, ekran/Composite + Tonemap 0.4 | iyi |
| IssSavunma/SonsuzNobet | açılış | 7.9 | 1.6 | 302 | 761 | 5 | 35/332 | arazi/Dünya 5.5, ekran/Atmosphere Sky (HLSL) 0.5, ekran/Composite + Tonemap 0.4 | iyi |
| IssSavunma/SonsuzNobet | aşağı | 17.6 | 2.2 | 293 | 592 | 5 | 102/400 | arazi/Dünya 16.0, ekran/Composite + Tonemap 0.4, model/muhafiz.glb 0.2 | hedefin üstünde |
| IssSavunma/SonsuzNobet | ufuk | 6.5 | 1.2 | 290 | 728 | 5 | 47/337 | arazi/Dünya 4.0, ekran/Atmosphere Sky (HLSL) 0.5, model/ISS.glb 0.4 | iyi |
| IssSavunma/SonsuzNobet | yakın Dünya | 17.6 | 1.9 | 144 | 313 | 3 | 257/385 | arazi/Dünya 16.6, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | hedefin üstünde |
| Ornekler/IkiCisim | T+60 s | 0.7 | 0.2 | 12 | 0 | 1 | 0/2 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/IkiCisim | açılış | 0.7 | 0.2 | 12 | 0 | 1 | 0/2 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/IkiCisim | aşağı | 0.7 | 0.1 | 12 | 0 | 1 | 0/2 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/IkiCisim | ufuk | 0.7 | 0.1 | 12 | 0 | 1 | 0/2 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/SekizFiguru | T+60 s | 0.7 | 0.2 | 12 | 0 | 1 | 0/3 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/SekizFiguru | açılış | 0.7 | 0.3 | 12 | 0 | 1 | 0/3 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/SekizFiguru | aşağı | 0.7 | 0.2 | 12 | 0 | 1 | 2/3 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Ornekler/SekizFiguru | ufuk | 0.7 | 0.4 | 12 | 0 | 1 | 0/3 | ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2, ekran/Bloom Upsample (tent) 0.1 | iyi |
| Test/GokyuzuDogrulama | T+60 s | 1.3 | 0.2 | 22 | 32 | 2 | 25/31 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/GokyuzuDogrulama | açılış | 1.3 | 0.3 | 22 | 32 | 2 | 25/31 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/GokyuzuDogrulama | aşağı | 1.3 | 0.1 | 22 | 32 | 2 | 25/31 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/GokyuzuDogrulama | ufuk | 1.3 | 0.1 | 22 | 32 | 2 | 25/31 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/GokyuzuDogrulama | yakın Dünya | 13.3 | 1.2 | 148 | 320 | 3 | 25/156 | arazi/Dünya 12.2, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/KenetlenmeTesti | T+60 s | 1.6 | 1.4 | 142 | 163 | 5 | 171/185 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, model/ay_modulu.glb 0.2 | iyi |
| Test/KenetlenmeTesti | açılış | 1.6 | 1.6 | 35 | 93 | 5 | 171/185 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, model/ay_modulu.glb 0.2 | iyi |
| Test/KenetlenmeTesti | aşağı | 9.9 | 0.9 | 147 | 303 | 4 | 179/306 | arazi/Ay 8.7, ekran/Composite + Tonemap 0.4, model/ay_modulu.glb 0.3 | iyi |
| Test/KenetlenmeTesti | ufuk | 1.5 | 0.5 | 134 | 94 | 5 | 179/185 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, model/ay_modulu.glb 0.2 | iyi |
| Test/KenetlenmeTesti | yakın Ay | 11.5 | 1.2 | 405 | 732 | 3 | 185/324 | arazi/Ay 10.2, ekran/Composite + Tonemap 0.4, gölge/harita 0.4 | iyi |
| Test/OrionBulusma | T+60 s | 1.9 | 1.0 | 259 | 534 | 2 | 23/191 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, model/ISS.glb 0.3 | iyi |
| Test/OrionBulusma | açılış | 2.9 | 1.2 | 259 | 534 | 2 | 23/191 | model/ISS.glb 0.5, ekran/Composite + Tonemap 0.5, ekran/Atmosphere Sky (HLSL) 0.4 | iyi |
| Test/OrionBulusma | aşağı | 1.9 | 0.6 | 259 | 534 | 2 | 23/191 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, model/ISS.glb 0.3 | iyi |
| Test/OrionBulusma | ufuk | 2.1 | 0.7 | 259 | 534 | 3 | 23/191 | ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3, model/ISS.glb 0.3 | iyi |
| Test/OrionBulusma | yakın Ay | 11.2 | 1.5 | 404 | 732 | 3 | 185/324 | arazi/Ay 10.1, ekran/Composite + Tonemap 0.4, gölge/harita 0.4 | iyi |
| Test/SavasModelleri | T+60 s | 6.5 | 1.2 | 265 | 813 | 5 | 38/287 | arazi/Dünya 3.0, model/muhafiz.glb 1.2, ekran/Atmosphere Sky (HLSL) 0.9 | iyi |
| Test/SavasModelleri | açılış | 9.8 | 1.4 | 298 | 889 | 5 | 38/320 | arazi/Dünya 6.6, model/muhafiz.glb 1.2, ekran/Atmosphere Sky (HLSL) 0.6 | iyi |
| Test/SavasModelleri | aşağı | 13.7 | 1.0 | 106 | 266 | 5 | 67/157 | arazi/Dünya 11.1, model/muhafiz.glb 1.5, ekran/Composite + Tonemap 0.4 | iyi |
| Test/SavasModelleri | ufuk | 2.6 | 0.4 | 57 | 153 | 5 | 67/108 | model/muhafiz.glb 1.3, ekran/Composite + Tonemap 0.4, ekran/Atmosphere Sky (HLSL) 0.3 | iyi |
| Test/SavasModelleri | yakın Dünya | 15.8 | 1.4 | 140 | 302 | 3 | 108/231 | arazi/Dünya 14.6, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/Yorunge | açılış | 18.7 | 2.0 | 484 | 1062 | 3 | 29/496 | arazi/Dünya 15.6, ekran/Atmosphere Sky (HLSL) 1.2, model/orion_govde.glb 0.6 | hedefin üstünde |
| Test/Yorunge | T+60 s | 12.9 | 1.9 | 432 | 944 | 3 | 29/445 | arazi/Dünya 10.1, ekran/Atmosphere Sky (HLSL) 0.9, model/orion_govde.glb 0.6 | iyi |
| Test/Yorunge | ufuk | 17.0 | 1.3 | 368 | 795 | 5 | 29/380 | arazi/Dünya 14.1, ekran/Atmosphere Sky (HLSL) 1.0, model/orion_govde.glb 0.6 | hedefin üstünde |
| Test/Yorunge | aşağı | 14.6 | 0.7 | 148 | 290 | 3 | 29/161 | arazi/Dünya 12.7, model/orion_govde.glb 0.5, ekran/Composite + Tonemap 0.4 | iyi |
| Test/Yorunge | yakın Dünya | 13.8 | 0.7 | 140 | 302 | 3 | 73/196 | arazi/Dünya 12.6, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |
| Test/Yorunge | yakın Ay | 12.9 | 0.8 | 166 | 364 | 3 | 73/223 | arazi/Ay 11.8, ekran/Composite + Tonemap 0.4, ekran/Bloom Downsample (13-tap) 0.2 | iyi |

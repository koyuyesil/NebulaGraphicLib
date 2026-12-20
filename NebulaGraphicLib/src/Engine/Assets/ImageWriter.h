#pragma once

// Görüntü yazma: PNG (8 bit RGB/RGBA, kayıpsız) ve PFM (32 bit float RGB, doğrusal HDR).
//
//  PNG: W3C "Portable Network Graphics (PNG) Specification (Third Edition)"; satır süzgeci her satırda beş süzgeçten
//  mutlak işaretli toplamı en küçük olan (§12.8 önerisi), sıkıştırma zlib/deflate (RFC 1950, RFC 1951): sabit Huffman
//  kodlu tek blok, 32 KiB pencereli LZ77 (karma zinciri). Dış kütüphane gerekmez.
//  PFM: Portable Float Map (Netpbm/Debevec biçimi): "PF" başlığı, ölçek −1 (küçük sonlu), satırlar alttan üste.
//  Yakalama (Runtime/Capture) sahnenin ton eşlemesiz ışıklılığını yapay öğrenme için bununla yazar.

#include <cstdint>
#include <string>
#include <vector>

namespace Nebula
{
    namespace ImageWriter
    {
        // rgba: genişlik×yükseklik×4 float, ilk satır üstte, [0,1] (kırpılır). alpha = false: RGB yazar.
        bool WritePng(const std::string& utf8Path, const std::vector<float>& rgba, uint32_t width, uint32_t height, bool alpha, std::string* error);
        // 8 bitlik veriden (genişlik×yükseklik×kanal, kanal 3 ya da 4).
        bool WritePng8(const std::string& utf8Path, const uint8_t* pixels, uint32_t width, uint32_t height, int channels, std::string* error);
        // rgba: ilk satır üstte; yalnız RGB yazılır.
        bool WritePfm(const std::string& utf8Path, const std::vector<float>& rgba, uint32_t width, uint32_t height, std::string* error);

        // Bellekte PNG kodlama (testler ve köprü için).
        std::vector<uint8_t> EncodePng8(const uint8_t* pixels, uint32_t width, uint32_t height, int channels);
        // zlib akışı (RFC 1950) — yalnız kodlama.
        std::vector<uint8_t> ZlibCompress(const uint8_t* data, size_t size);
    }
}

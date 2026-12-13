#pragma once

// Motor içinde dosya yolları UTF-8 std::string olarak taşınır. İşletim sistemine giderken bu yardımcıyla
// std::filesystem::path'e çevrilir (Windows'ta UTF-16'ya doğru dönüşüm; Win32 başlığı gerektirmez).

#include <filesystem>
#include <string>

namespace Nebula::Core
{
    inline std::filesystem::path Utf8Path(const std::string& utf8)
    {
        // C++17 u8path; C++20'de char8_t kurucusu tercih edilir.
        return std::filesystem::u8path(utf8);
    }

    inline std::string PathToUtf8(const std::filesystem::path& p)
    {
        const auto s = p.u8string();
        return std::string(s.begin(), s.end());
    }
}

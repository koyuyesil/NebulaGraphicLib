#pragma once

// Çalışma zamanı yolları.
//  - İçerik kökü: sahne, model, doku ve betik yolları buna göre görelidir. Düzenleyicide proje klasörü
//    (başlatıldığı çalışma klasörü), dışa aktarılan oyunda exe'nin yanındaki "Game" klasörü.
//    Göreli yolların her yerde aynı çözülmesi için içerik kökü süreç çalışma klasörü yapılır.
//  - Kullanıcı verisi: ayarlar ve kayıtlar (%APPDATA%/<Oyun>); oyun klasörü salt okunur olabilir.

#include <filesystem>
#include <string>

namespace NebulaApp::Paths
{
    // Çalışan exe'nin klasörü.
    std::filesystem::path ExecutableDirectory();

    // İçerik kökünü ayarlar ve süreç çalışma klasörü yapar. Başarısızsa false.
    bool EnterContentRoot(const std::filesystem::path& root);
    std::filesystem::path ContentRoot();

    // Kullanıcıya özel yazılabilir klasör (yoksa oluşturulur). Windows: %APPDATA%\<appName>.
    std::filesystem::path UserDataDirectory(const std::string& appName);

    // Dosya adı için güvenli hale getirir (\ / : * ? " < > | ve denetim karakterleri '_').
    std::string SanitizeFileName(const std::string& name);
}

#pragma once

// Çalışma zamanı yolları.
//  - İçerik kökü: sahne, model, doku ve betik yolları buna göre görelidir. Düzenleyicide proje klasörü
//    (başlatıldığı çalışma klasörü), dışa aktarılan oyunda exe'nin yanındaki "Game" klasörü.
//    Göreli yolların her yerde aynı çözülmesi için içerik kökü süreç çalışma klasörü yapılır.
//  - Kullanıcı verisi: ayarlar ve kayıtlar (%APPDATA%/<Oyun>); oyun klasörü salt okunur olabilir.

#include <filesystem>
#include <string>
#include <vector>

namespace NebulaApp::Paths
{
    // Çalışan exe'nin klasörü.
    std::filesystem::path ExecutableDirectory();

    // İçerik kökünü arar: <exe>/Game, <exe>, sonra exe'nin üst klasörleri (en çok 4 düzey) içinde projectFile'ı taşıyan ilki.
    // Bulunamazsa <exe>/Game döner (dışa aktarılan oyunun beklenen yeri; hata iletisi orayı gösterir).
    std::filesystem::path FindContentRoot(const std::filesystem::path& exeDirectory, const char* projectFile);

    // Düzenleyici doğrudan exe'den açıldığında düzenlenecek proje. Derleme, içeriği <exe>/Game altına kopyalar ve kaynak
    // klasörün yolunu <exe>/Game/.nebula-kaynak dosyasına yazar: kaynak duruyorsa o döner (kaydedilen sahne projeye gider),
    // yoksa <exe>/Game. İkisi de yoksa boş.
    std::filesystem::path FindEditorProject(const std::filesystem::path& exeDirectory, const char* projectFile);

    // İçerik kökünü ayarlar ve süreç çalışma klasörü yapar. Başarısızsa false.
    bool EnterContentRoot(const std::filesystem::path& root);
    std::filesystem::path ContentRoot();

    // Komut satırı bağımsız değişkenleri, UTF-8. Windows'ta main'in argv'si ANSI kod sayfasındadır (1254 dışındaki harfler
    // kaybolur); bu yüzden süreç komut satırı CommandLineToArgvW ile okunur. argc/argv yalnız yedektir.
    std::vector<std::string> CommandLineArguments(int argc, char** argv);

    // Kullanıcıya özel yazılabilir klasör (yoksa oluşturulur). Windows: %APPDATA%\<appName>.
    std::filesystem::path UserDataDirectory(const std::string& appName);

    // Dosya adı için güvenli hale getirir (\ / : * ? " < > | ve denetim karakterleri '_').
    std::string SanitizeFileName(const std::string& name);
}

#pragma once

// Projedeki içerik dosyaları. Kural: sahnenin kullandığı her dosya proje klasöründedir ve sahneye göreli yolla yazılır;
// böylece proje başka makinede ve derleme klasöründeki kopyasında (<çıktı>/Game) eksiksiz açılır.

#include <filesystem>
#include <string>
#include <vector>

namespace NebulaApp::ProjectAssets
{
    // Proje dışındaki modeli yan dosyalarıyla (glTF: .bin ve dokular; OBJ: .mtl ve dokular) Assets/Models/<ad>/ altına
    // kopyalar ve projedeki yolu döner. Model zaten projedeyse yolu değişmeden döner. Hata: boş döner, error dolar.
    // missing: modelin andığı ama bulunamayan ya da model klasörünün dışında kalan dosyalar.
    std::string AdoptModel(const std::string& path, const std::filesystem::path& projectRoot, std::vector<std::string>* missing, std::string* error);

    // Editörün kendi dosyaları (Assets/Objects altında temel şekiller): <exe>/Editor, SDK paketi ya da motor kaynağı. Yoksa boş.
    std::filesystem::path EditorResources();

    // Projedeki sahneler: Scenes/**/*.nscene, projeye göreli yol, adla sıralı.
    std::vector<std::string> SceneFiles(const std::filesystem::path& projectRoot);
}

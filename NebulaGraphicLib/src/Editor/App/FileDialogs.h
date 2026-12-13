#pragma once

// Yerel dosya iletişim kutuları (Windows ortak iletişim kutuları, comdlg32). Yollar UTF-8 döner; iptalde boş dize.

#include <string>

namespace NebulaApp
{
    std::string OpenSceneFileDialog(void* ownerWindow);
    std::string SaveSceneFileDialog(void* ownerWindow, const std::string& suggestedName);
    // 3D model (OBJ, glTF) seçimi.
    std::string OpenModelFileDialog(void* ownerWindow);
    // Doku görüntüsü (PNG, JPEG, TGA, BMP) seçimi.
    std::string OpenImageFileDialog(void* ownerWindow);
    // Klasör seçimi (dışa aktarma hedefi). initialDir boş olabilir.
    std::string PickFolderDialog(void* ownerWindow, const std::string& title, const std::string& initialDir);
    // Klasörü veya dosyayı işletim sisteminin dosya gezgininde / varsayılan uygulamasında açar.
    void OpenInShell(const std::string& path);
}

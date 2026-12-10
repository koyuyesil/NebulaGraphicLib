#pragma once

// Yerel dosya iletişim kutuları (Windows ortak iletişim kutuları, comdlg32). Yollar UTF-8 döner; iptalde boş dize.

#include <string>

namespace NebulaApp
{
    std::string OpenSceneFileDialog(void* ownerWindow);
    std::string SaveSceneFileDialog(void* ownerWindow, const std::string& suggestedName);
}

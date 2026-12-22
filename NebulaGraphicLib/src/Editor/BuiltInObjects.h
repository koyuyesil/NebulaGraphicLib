#pragma once

// Yerleşik nesne varlıkları: yalnız temel şekiller (shape_*). Dosyadaki hali (editörün Assets/Objects klasörü, sonra projenin
// Assets/Objects klasörü) geçerlidir. Top, blok, zemin, ışık, oyuncu gibi nesneler projenin dosyalarıdır; yeni projeye
// şablondan (sdk/templates/Assets/Objects) kopyalanır.

#include "../Engine/Scene/ObjectAsset.h"

#include <string>
#include <vector>

namespace NebulaApp
{
    constexpr const char* ObjectAssetDirectory = "Assets/Objects";

    // shapeMeshes: yerleşik mesh adları (PrimitiveCache sırası).
    void AddBuiltInObjectAssets(Nebula::ObjectAssetLibrary& library, const std::vector<std::string>& shapeMeshes);
}

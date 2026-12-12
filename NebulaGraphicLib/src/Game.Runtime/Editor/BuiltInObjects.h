#pragma once

// Yerleşik nesne varlıkları: şimdiye kadar düzenleyicide oluşturulabilen tüm nesneler (şekiller, fiziksel malzemeden
// toplar ve bloklar, zemin, duvar, ışık, oyuncu, toplanabilir). Proje klasöründe Assets/Objects altına .nobject
// dosyası olarak yazılır; kullanıcı dosyayı değiştirirse dosyadaki hali kullanılır.

#include "../../Engine/Scene/ObjectAsset.h"

#include <string>
#include <vector>

namespace NebulaApp
{
    constexpr const char* ObjectAssetDirectory = "Assets/Objects";

    // shapeMeshes: yerleşik mesh adları (PrimitiveCache sırası).
    void AddBuiltInObjectAssets(Nebula::ObjectAssetLibrary& library, const std::vector<std::string>& shapeMeshes);
}

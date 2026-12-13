#pragma once

// Fareyle nesne seçme (picking).
//
// Yöntem: ekran noktası ters izdüşümle dünya uzayında bir ışına çevrilir, ışın her nesnenin model uzayına
// taşınır (ters model matrisi: ölçek/dönüş doğru işlenir) ve mesh üçgenleriyle kesiştirilir.
//  - Işın–üçgen kesişimi: Möller & Trumbore 1997, "Fast, Minimum Storage Ray-Triangle Intersection",
//    Journal of Graphics Tools 2(1); Akenine-Möller ve ark., "Real-Time Rendering", 4. bs., §22.8.
//  - Üçgeni olmayan mesh'ler (nokta bulutu, yalnız çizgi) için sınır küresi: ışın–küre kesişimi (RTR §22.6).
// Sonuç geometrik olarak kesindir (piksel çözünürlüğüne bağlı değildir) ve iki grafik API'sinde aynıdır:
// GPU'dan geri okuma (D3D11 ara doku / OpenGL glReadPixels farkı) gerekmez.

#include "../Engine/Scene/Scene.h"
#include "../Runtime/Rendering/ViewerRendering.h"

namespace NebulaApp
{
    // 4x4 matrisin tersi (kofaktör açılımı). Tekil matriste false döner.
    bool InvertMatrix(const Mat4& m, Mat4& out);

    // Ekran noktasından çıkan ışının y = planeY yatay düzlemiyle kesişimi (ışın–düzlem, RTR §22.7).
    // Işın düzleme paralelse veya kesişim kameranın arkasındaysa false.
    bool ScreenToHorizontalPlane(const Mat4& viewProjection, float ndcX, float ndcY, float planeY, Vec3& out);

    // ndcX, ndcY: [-1, 1] normalize cihaz koordinatı (y yukarı). Hiçbir nesne yoksa InvalidEntity.
    // viewProjection çizim uzayında (kameraya göreli); origin o uzayın dünya konumu (bkz. FrameContext).
    Nebula::EntityId PickEntity(const Nebula::Scene& scene, PrimitiveCache& meshes, const Mat4& viewProjection, const DVec3& origin,
        float ndcX, float ndcY, float creaseAngle);
}

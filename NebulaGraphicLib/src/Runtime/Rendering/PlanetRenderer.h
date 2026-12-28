#pragma once

// Gök cismi yüzeyi, bütün küre: "planet:<nesne adı>" mesh adı, o adlı nesnenin kraterli/topoğrafyalı küre
// çarpıştırıcısını (CraterTerrain::Height) çizer. Görünen yüzey çarpışma yüzeyidir (köşeler tam üstündedir).
//
// YÖNTEM: öbekli ayrıntı düzeyi ("Chunked LOD", Ulrich 2002, "Rendering Massive Terrains using Chunked Level of
// Detail Control", SIGGRAPH kursu; Cozzi & Ring, "3D Engine Design for Virtual Globes", 2011, böl. 12–14).
//  - Küp-küre: küpün 6 yüzü dörtlü ağaçla bölünür; yön = normalize(n + a tan(πs/4) + b tan(πt/4)) (tanjant eşlemesi:
//    öbek boyları küre üzerinde düzgüne yakın).
//  - Öbek: 33 × 33 köşe ızgarası + etek (skirt: kenar köşelerinin içe indirilmiş kopyası; komşu düzeyler arasındaki
//    T-kavşak çatlaklarını kapatır, Ulrich §4).
//  - Geometrik hata ε: hücre ortasındaki gerçek yüzey noktasının, hücre köşelerinin doğrusal ortalamasından uzaklığının
//    en büyüğü (öbek kurulurken ölçülür). Ekran hatası ρ = ε K / D, K = görüntü yüksekliği / (2 tan(fov/2)), D gözün
//    öbeğin sınır küresine uzaklığı. ρ > τ ise (ya da hücre ekranda CellPixels pikselden büyükse) öbek bölünür.
//  - Göreli merkez (RTC, Cozzi & Ring §5.3): köşeler öbek merkezine göre float; merkez double, çizimde kameraya göre.
//  - Ayıklama: görüş hacminin yan düzlemleri (Gribb & Hartmann 2001) ve ufuk (Ring 2013, "Horizon culling": küre
//    yarıçapı en küçük yüzey yarıçapı; öbek köşeleri en yüksek yarıçapta sınanır, içe doğru ışın da örtülü kalır).
//  - Gölgelenme: öbek başına nesne uzayı normal haritası (NormalTexels², RGBA16F, tam mip zinciri). Her teksel, kapladığı
//    yüzey parçasındaki analitik normallerin kutu süzgeçli ortalamasıdır (NormalSamples² alt örnek; normalleştirilmez).
//    Köşe normali ara değerlemesinin aksine ızgaradan ince ayrıntı (krater sırtı) taşır; uzaktan bakılınca mip zinciri
//    ayrıntıyı ortalar, örtüşme (aliasing) olmaz. Ortalamanın kısalan boyu gölgelendiricide pürüzlülüğe çevrilir
//    (PbrShaders.h, vMF / Toksvig). Kaynak: Cozzi & Ring böl. 12–13 (öbek başına normal haritası), Real-Time Rendering
//    4. bs. §6.2.2 (mip) ve §9.13.1 (normal dağılımı süzme).
//  - Geomorph (Ulrich 2002 §5; Cozzi & Ring böl. 14): her köşe, ebeveyn öbeğin aynı noktadaki yüzeyine giden farkı taşır
//    (ızgaranın çift dizinli köşelerinde 0; tek dizinlilerde ebeveynin kenar ya da köşegen ortası). Çizimde köşe =
//    konum + fark × m. Bölünme uzaklığı D = max(ε K / τ, teksel K / TexelPixels) (sınır küresine uzaklık D'nin altına
//    inince öbek bölünür). Öbek başına m = (d_ebeveyn − D_öbek) / (D_ebeveyn − D_öbek), [0, 1]'e sıkıştırılmış:
//    öbek göründüğü anda d_ebeveyn = D_ebeveyn → m = 1 (ebeveyn şekli; sıçrama yok); öbek bölünürken d_öbek = D_öbek ve
//    d_ebeveyn ≤ d_öbek → m = 0 (kendi şekli; çocukları m = 1 ile tam bu şekli gösterir). Birleşme de tersinden sıçramasızdır.
//    Komşu öbeklerin m'si farklı olabilir; aradaki dar çatlakları etekler örter (Ulrich §4–5). Normal haritası da ebeveynin
//    haritasıyla aynı m ile karışır (PbrShaders.h).
//  - Kurulum sırası: karede istenen öbekler önceliğe göre başlatılır (öncelik = ebeveynin bölünme uzaklığı / ebeveynin
//    uzaklığı: eşiği en çok aşılmış, yani en gecikmiş ayrıntı önce; kökler en önde).
//  - Öbekler arka iş parçacıklarında kurulur (CPU veri hazırlar), GPU'ya ana iş parçacığında yüklenir. Bir öbeğin
//    dört çocuğu hazır olana kadar kendisi çizilir. Uzun süre kullanılmayan alt ağaçlar silinir.
// Konum ve dönüş: cisim nesnesinin konumu ve dönüşü (öbekler yerel eksende kurulur, çizimde model matrisi dönüşü taşır;
// fizik de CraterTerrain::SetOrientation ile aynı dönüşü kullanır). Dönen gezegen (dönmeyen çerçevede Dünya) böyle çizilir.
// Mesh nesnesinin kendi dönüşümü kullanılmaz; malzemesi kullanılır (renk haritası eşdikdörtgen UV ile örneklenir).
// Kademeli görüntü (SurfaceMaterial::imagery, Assets/ImageryPyramid.h): verilmişse her öbek kurulurken kendi renk dokusunu
// (ColorTexels², BC7) pafta piramidinden hazırlar; düzey öbeğin teksel açısından seçilir (yakında ince, uzakta kaba
// paftalar; Google Earth benzeri). Geomorph sırasında ebeveyn öbeğin rengiyle aynı m ile karışır (geçişte sıçrama olmaz).

#include "../../Engine/Graphics/Renderer/Renderer.h"
#include "../../Engine/Scene/Scene.h"
#include "ViewerRendering.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace NebulaApp
{
    class PlanetRenderer
    {
    public:
        static constexpr const char* Prefix = "planet:";
        static bool IsPlanetMesh(const std::string& mesh) { return mesh.rfind(Prefix, 0) == 0; }
        static std::string SourceOf(const std::string& mesh) { return IsPlanetMesh(mesh) ? mesh.substr(7) : std::string(); }

        static constexpr int GridCells = 32;       // öbek kenarı başına hücre (33 × 33 köşe)
        static constexpr int MaxLevel = 20;        // Ay'da en ince hücre ~8 cm
        static constexpr double Tau = 1.0;         // izin verilen ekran hatası (piksel)
        static constexpr int NormalTexels = 128;   // öbek normal haritası kenarı (teksel; hücre başına ~4)
        static constexpr int ColorTexels = 256;    // öbek renk dokusu kenarı (kademeli görüntü): teksel ekranda en çok 0,75 piksel
        static constexpr int MinColorTexels = 32;  // haritadan ince öbekte: veri pikseli başına en az iki teksel yeter
        static constexpr int NormalSamples = 2;    // teksel başına kenar boyunca alt örnek (kutu süzgeci)
        static constexpr double TexelPixels = 1.5; // normal haritası tekselinin ekranda en büyük boyu (piksel)

        struct Chunk
        {
            std::shared_ptr<Nebula::Mesh> mesh;
            std::shared_ptr<Nebula::Texture> normalMap;   // nesne uzayı, normalleştirilmemiş ortalama (RGBA16F)
            std::shared_ptr<Nebula::Texture> parentNormalMap; // geomorph: ebeveynin haritası (kökte yok)
            std::shared_ptr<Nebula::Texture> colorMap;        // kademeli görüntüden renk (sRGB; normal haritasıyla aynı UV)
            std::shared_ptr<Nebula::Texture> parentColorMap;  // geomorph: ebeveyninki
            bool nightInAlpha = false;                        // renk dokusunun alfası gece ışıkları ayrıntısı (√L)
            double morph = 0.0;                           // geomorph katsayısı m (1: ebeveyn şekli)
            int quadrant = 0;                             // ebeveyn içindeki çeyrek: bit 0 s yönü, bit 1 t yönü
            DVec3 center;        // dünya
            DVec3 local;         // cisim merkezine göre, yerel eksende (ayrıntı dokusunun başlangıcı)
            double radius = 0.0; // sınır küresi
            double rotation[9] = { 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 };   // cismin dönüşü (gövde → dünya, satır düzeni)
        };
        struct Stats
        {
            size_t nodes = 0, drawn = 0, pending = 0, built = 0;
            std::string error;
        };

        PlanetRenderer();
        ~PlanetRenderer();
        void Initialize(Nebula::Renderer& renderer) { m_renderer = &renderer; }
        void Shutdown();

        // Bu karede çizilecek öbekleri seçer (gerekirse yeni öbek kurulumu başlatır). body: çarpıştırıcılı cisim.
        // imagery: kademeli görüntü klasörü (çözülmüş yol; boşsa malzemenin eşdikdörtgen renk haritası kullanılır).
        void Select(const std::string& meshName, const Nebula::Entity& body, const FrameContext& frame, std::vector<Chunk>& out,
            const std::string& imagery = {}, const std::string& nightImagery = {});
        // Bu karede adı geçmeyen gezegenleri bırakır (kare sonunda çağrılır).
        void EndFrame();
        Stats GetStats() const;   // son tamamlanan karenin sayıları

        // GPU'suz öbek verisi (test ve araçlar): köşeler öbek merkezine göre, merkez cisim merkezine göre (center).
        // İlk (GridCells + 1)² köşe yüzey ızgarasıdır, sonrakiler etek. error: ölçülen geometrik hata (m).
        // normals: NormalTexels² × 3 float (satır satır, t yönünde), ortalama normaller.
        static Nebula::MeshDescription BuildChunkMesh(const Nebula::ColliderComponent& collider, double radius, int face,
            double s0, double t0, double size, double center[3], double* error = nullptr, std::vector<float>* normals = nullptr);
        // Normal haritası dokusunun koordinatı: öbek içi kesir f ∈ [0, 1] → teksel merkezleri öbek kenarlarına oturur.
        static double NormalUV(double f) { return (0.5 + f * (NormalTexels - 1)) / NormalTexels; }
        // Geomorph katsayısı: ebeveynin sınır küresine uzaklık, ebeveynin ve öbeğin bölünme uzaklıkları (yukarıda).
        static double MorphFactor(double parentDistance, double parentSplit, double ownSplit)
        {
            if (!(parentSplit > ownSplit)) return 0.0;   // tekdüze olmayan hata (nadir): morph aralığı yok
            const double m = (parentDistance - ownSplit) / (parentSplit - ownSplit);
            return m < 0.0 ? 0.0 : (m > 1.0 ? 1.0 : m);
        }

    private:
        struct Planet;
        struct Node;
        struct ParentInfo { const Node* node = nullptr; double distance = 0.0, split = 0.0; int quadrant = 0; };
        void Visit(Planet& planet, Node& node, const FrameContext& frame, const DVec3& center, const ParentInfo& parent, std::vector<Chunk>& out);
        void Request(Planet& planet, Node& node, double priority);
        void StartRequests();
        struct PendingRequest { Planet* planet; Node* node; double priority; };
        std::vector<PendingRequest> m_requests;   // bu karede istenenler (StartRequests'te başlatılır)

        Nebula::Renderer* m_renderer = nullptr;
        std::map<std::string, std::unique_ptr<Planet>> m_planets;
        uint64_t m_frame = 0;
        size_t m_inFlight = 0;
        size_t m_uploads = 0;
        Stats m_stats;   // bu kare (birikir)
        Stats m_last;    // son tamamlanan kare
        double m_rotation[9] = { 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 };   // Select'teki cismin dönüşü
    };
}

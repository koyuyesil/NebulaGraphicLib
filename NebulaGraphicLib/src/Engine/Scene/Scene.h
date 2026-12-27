#pragma once

// Sahne modeli: varlık (entity) + isteğe bağlı bileşenler.
// Yöntem: bileşen tabanlı nesne modeli (Gregory, "Game Engine Architecture", 3. bs., §16.2 "Runtime Object Model
// Architectures", bileşen kompozisyonu). Her bileşen yalnızca veri taşır; davranışı sistemler (fizik, animasyon,
// çizim) her karede sahne üzerinde çalıştırır. Bu katman grafik API'sine ve arayüze bağımlı değildir.

#include "../Animation/Humanoid.h"
#include "../Assets/SurfaceMaterial.h"
#include "../Combat/CombatTypes.h"
#include "../Core/ComputeBackend.h"
#include "../Gameplay/PaddleGame.h"
#include "../Physics/AirData.h"
#include "../Geometry/PrimitiveFactory.h"
#include "../Vehicle/ApsisManeuver.h"
#include "../Vehicle/EntryTargeting.h"
#include "../Vehicle/AscentGuidance.h"
#include "../Vehicle/VehicleDynamics.h"
#include "../Effects/EnergyEffects.h"
#include "../Effects/ParticleSystem.h"

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace Nebula
{
    using EntityId = uint32_t;
    constexpr EntityId InvalidEntity = 0;

    // Konum (m), Euler açıları (derece) ve ölçek. Dönme M = Rz(γ)·Ry(β)·Rx(α), rotationDeg = (α, β, γ): sabit eksenlerde
    // önce X, sonra Y, sonra Z etrafında; gövde eksenlerinde ters sıra Z, Y′, X″ (Diebel 2006, "Representing Attitude", §5).
    struct TransformComponent
    {
        Geometry::DVec3 position{ 0, 0, 0 };          // dünya konumu, double (bkz. Math::DVec3)
        Geometry::Vec3 rotationDeg{ 0, 0, 0 };
        Geometry::Vec3 scale{ 1, 1, 1 };
    };

    // Görsel model: mesh kütüphanesinden adla seçilir (ileride dosyadan yüklenen modeller de aynı adla bağlanır).
    struct MeshRendererComponent
    {
        std::string mesh = "Cube";
        bool visible = true;
        // Nesneye özgü çizgi rengi (sRGB, tel kafes/katı modları). Kapalıysa Efekt ayarlarındaki ortak renk kullanılır.
        bool useColor = false;
        float color[3] = { 1.0f, 1.0f, 1.0f };
        // "Gerçekçi (PBR)" görünüm modunun malzemesi ve gölge davranışı.
        // İçe aktarılan modelin kendi malzemeleri varsa (alt mesh başına) ve useModelMaterials açıksa onlar kullanılır;
        // kapalıysa bu tek malzeme tüm alt mesh'lere uygulanır.
        SurfaceMaterial material;
        bool useModelMaterials = true;
        // Modelin kendi yayıcı ışımasının çarpanı (dosyada "emissivescale"): aynı model farklı ışık düzeyli sahnelerde
        // kullanılırken yayıcı birimi sahnenin fiziksel ölçeğine uydurulur (ör. kabin pencereleri). 1: değiştirme.
        float emissiveScale = 1.0f;
        bool castShadows = true;
        bool receiveShadows = true;
    };

    // Nokta ışık (Transform konumunda). Işınım E = renk × şiddet / d², menzilde yumuşakça sıfıra iner
    // (Karis 2013). Çizici en çok 8 nokta ışık kullanır (kameraya en yakın olanlar).
    struct LightComponent
    {
        float color[3] = { 1.0f, 0.85f, 0.6f };  // sRGB
        float intensity = 15.0f;
        float range = 8.0f;                      // m
        bool enabled = true;
        // Yanıp sönme (seyir/çarpışma önleme ışığı): blinkPeriod > 0 ise ışık her dönemin başında blinkOn saniye yanar
        // (blinkPhase: sahne saatine eklenen kayma). Sönükken ışık ve varlığın lamba mesh'i çizilmez (Effects/BlinkingLights).
        float blinkPeriod = 0.0f, blinkOn = 0.0f, blinkPhase = 0.0f;   // s
        // Renk döngüsü (kabin LED'i): cyclePeriod > 0 ise renk tonu bu sürede bir tur döner (Effects/CabinLights).
        float cyclePeriod = 0.0f, cyclePhase = 0.0f;   // s, tur
        bool lit = true;                         // durum (kaydedilmez)
    };

    // Animasyon (fizik değildir): nesneyi sabit açısal hızla döndürür.
    struct RotatorComponent
    {
        Geometry::Vec3 degreesPerSecond{ 0, 25, 0 };
        bool enabled = true;
    };

    // Rijit cisim (öteleme dinamiği). Birimler SI: kg, m, m/s.
    // Kütle merkezinde toplanmış kütle; dönme dinamiği henüz modellenmez. Çarpışma için ColliderComponent gerekir.
    struct RigidBodyComponent
    {
        double mass = 1.0;                 // kg
        double velocity[3] = { 0, 0, 0 };  // m/s
        bool useGravity = true;            // sahnenin düzgün yerçekimi alanı (SceneEnvironment::gravity)
        bool mutualGravity = true;         // diğer cisimlerle Newton kütleçekimi (çift yönlü, momentum korunur)
        bool kinematic = false;            // kuvvetlerden etkilenmez; sabit hızla dışarıdan sürülür
        // Hava direnci (karesel sürükleme, Newton'un direnç yasası): F = -k |v| v, k = ½ ρ C_d A (kg/m).
        // Yalnızca oyun modunda uygulanır: hıza bağlı kuvvet, fizik modu çözücüsünün "adım içinde ivme sabit"
        // varsayımını bozar (kesin çarpışma zamanı polinomu geçersiz olur).
        double drag = 0.0;

        // Dış kuvvet (N): oyun kodu (ör. PlayerController) her karede yazar; fizik bu karenin tüm adımlarında
        // sabit uygular (girdi kare başına örneklenir). Dosyaya yazılmaz.
        double externalForce[3] = { 0, 0, 0 };

        // Fizik sisteminin iç durumu: konum çift duyarlıkla tutulur, Transform'a float olarak yazılır.
        // Transform dışarıdan (editör, oyun kodu) değiştirilirse fizik bir sonraki adımda yeni konumu alır.
        // Hız, kütle ve bayraklar da son yazılan değerle karşılaştırılır: dışarıdan değişiklik enerji ölçümünü sıfırlar.
        double simPosition[3] = { 0, 0, 0 };
        Geometry::DVec3 writtenPosition{ 0, 0, 0 };
        double writtenVelocity[3] = { 0, 0, 0 };
        double writtenMass = 0.0;
        int writtenFlags = -1;
        bool simSynced = false;
    };

    // Çarpışma şekli.
    //  - Küre: merkez Transform konumunda, dünya yarıçapı = radius × en büyük mutlak ölçek.
    //  - Düzlem: Transform konumundan geçen sonsuz düzlem; normal, yerel +Y ekseninin Transform dönüşüyle
    //    döndürülmüş halidir. Düzlem her zaman durağandır (sonsuz kütle).
    // Rijit cismi olmayan bir çarpıştırıcı durağan engeldir.
    enum class ColliderShape { Sphere, Plane, Count };
    const char* ColliderShapeName(ColliderShape shape);

    // Küre çarpıştırıcısının yüzeyine oyulmuş basit (çanak) krater: merkez yönü (küre merkezinden, dünya eksenlerinde
    // birim vektör) ve kenar sırtı yarıçapı (m, yüzey üzerinde yay uzunluğu). Profil: Physics/CraterTerrain.h.
    struct CraterFeature
    {
        double direction[3] = { 0.0, 1.0, 0.0 };
        double radius = 10.0;
    };

    // Tesviye edilmiş bölge (iniş pisti, üs zemini): merkez yönü çevresinde radius yay uzaklığına kadar yükseklik sabit
    // `height` (küre yarıçapına göre, m); radius ile radius + blend arasında arazi yüksekliğine C¹ geçiş (smoothstep).
    struct TerrainPad
    {
        double direction[3] = { 0.0, 1.0, 0.0 };
        double radius = 10.0;   // m
        double blend = 10.0;    // m
        double height = 0.0;    // m
    };

    // Kaya alanı: arazi küresinin yüzeyine boy dağılımına göre saçılan küçük kayalar (Physics/RockField.h). Yalnız görüntüdür,
    // çarpışmaz: araçları etkileyecek boydaki kayalar (≳ 0,5 m) çarpıştırıcılı ayrı varlık olmalıdır. "planet:<ad>" mesh'li
    // varlığa eklenir.
    struct RockFieldComponent
    {
        uint64_t seed = 1;
        double coverage = 0.02;         // k: kayaların kapladığı alan oranı (Golombek & Rapp 1997)
        double minDiameter = 0.05;      // m
        double maxDiameter = 0.5;       // m
        std::vector<std::string> meshes;   // "model:<yol>.glb"; "<yol>_lod1.glb" ve "<yol>_lod2.glb" varsa uzakta onlar
        struct Clearing { double direction[3] = { 0.0, 1.0, 0.0 }; double radius = 10.0; };   // kayasız bölge (pist, üs); m
        std::vector<Clearing> clearings;
    };

    struct ColliderComponent
    {
        ColliderShape shape = ColliderShape::Sphere;
        float radius = 1.0f;          // yerel yarıçap (Ico Sphere mesh'inin yarıçapı 1'dir)
        // Yalnız küre: yüzeye oyulmuş kraterler (gök cismi arazisi). Boşsa düz küre. Fizik (çarpışma anı, temas, ışın)
        // ve "terrain:<nesne adı>" yüzey ağı aynı yükseklik fonksiyonunu kullanır.
        std::vector<CraterFeature> craters;
        // Yalnız arazi küresi: tesviye bölgeleri; kraterler ve topoğrafyadan sonra, sırayla uygulanır.
        std::vector<TerrainPad> pads;
        // Yalnız küre: gerçek topoğrafya (Physics/ReliefMap.h, eşdikdörtgen 16 bit yükseklik haritası, içerik köküne göreli
        // yol). Haritanın yarıçapı = reliefBase + reliefScale × değer; yükseklik h = bu yarıçap − küre yarıçapı (kraterler
        // üstüne eklenir). reliefFrame: nesnenin yerel ekseninden cismin gövde çerçevesine (x asal meridyen, z kuzey kutbu)
        // dönüş, satır düzeninde 3×3.
        std::string reliefMap;
        double reliefBase = 0.0;
        double reliefScale = 1.0;
        double reliefFrame[9] = { 1.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 1.0 };
        // İsteğe bağlı bölgesel ince harita (ReliefPatch): aynı taban ve ölçek; pencere batı, güney, doğu, kuzey ve geçiş (derece).
        std::string reliefPatch;
        double reliefPatchWindow[4] = { 0.0, 0.0, 0.0, 0.0 };
        double reliefPatchBlend = 0.4;
        bool IsTerrain() const { return shape == ColliderShape::Sphere && (!craters.empty() || !reliefMap.empty()); }
        // Yalnızca oyun modunda kullanılır (fizik modunda çarpışma katsayısı sahne ayarındadır, bkz. SceneEnvironment).
        double restitution = 0.3;     // sekme katsayısı e
        double friction = 0.5;        // Coulomb sürtünme katsayısı μ
    };

    // Gök cismi ya da yörüngedeki yapay cisim: konumu ve yönelimi her karede tarihten hesaplanır (Physics/CelestialFrame.h).
    //  - body ≥ 0: Ephemeris::Body (Güneş, gezegenler, Dünya); JPL/IAU modelleri.
    //  - body = −1: parent cismi etrafında iki cisim (Kepler) yörüngesi; öğeler J2000 ekvatoral, SceneEnvironment::epochJd
    //    anında. Yönelim yerel yörünge çerçevesi (LVLH): model +X hız, +Y radyal dışa, +Z yörünge normali.
    struct CelestialBodyComponent
    {
        int body = -1;
        int parent = 3;                                  // Ephemeris::Body::Earth
        double semiMajorAxis = 0.0;                      // m
        double eccentricity = 0.0;
        double inclinationDeg = 0.0, raanDeg = 0.0, argPeriapsisDeg = 0.0, meanAnomalyDeg = 0.0;
    };

    // HUD işareti: nesnenin ekrandaki yerinin üstüne ters üçgen (▼), etiket ve uzaklık çizilir (oyuncu ve Oynat).
    // Gök cisimleri için bodyRadius > 0 verilir: gök haritası (M tuşu) cismi ayrı boyut ve uzaklık çarpanlarıyla gösterir.
    struct MarkerComponent
    {
        std::string label;                          // boşsa nesne adı
        float color[3] = { 1.0f, 0.85f, 0.35f };    // sRGB
        double bodyRadius = 0.0;                    // m: gerçek yarıçap (0: gök haritasında yok)
        bool showDistance = true;
    };

    // Görselleştirme: cismin geçtiği yolu çizgi olarak saklar.
    // İz (gidilen rota). Noktalar referans cismin konumuna göre saklanır (boşsa dünya orijinine göre); böylece iz cisimle
    // birlikte taşınır. Gök çerçevesi cisme bağlı dönüyorsa (CelestialFrame) iz o cismin yüzeyine göre yoldur: dönen
    // cisimde kapalı bir yörüngenin izi her turda cismin dönmesi kadar kayarak uzar (extras/docs/Roadmap.md, "İz ve dönen çerçeve").
    // Örnekleme: curveTolerance > 0 ise eğrilik uyarlamalı akışlı sadeleştirme (Opheim 1982; Reumann–Witkam 1974): atlanan
    // her ara noktanın son tutulan noktadan yeni noktaya uzanan doğru parçasına uzaklığı ε = curveTolerance·|p| sınırını
    // aşınca bir önceki nokta tutulur (|p| referansa uzaklık). Böylece düz kesimler az, kıvrımlar sık noktayla saklanır.
    struct TrailComponent
    {
        int maxPoints = 600;
        float minSpacing = 0.02f;           // m: bu kadar ilerlemeden yeni nokta eklenmez
        float color[4] = { 1.0f, 0.75f, 0.3f, 0.8f };
        float curveTolerance = 0.0f;        // göreli sapma sınırı (0: yalnız minSpacing)
        std::string reference;              // referans nesne adı (boş: dünya)
        std::deque<Geometry::DVec3> points; // çalışma anı verisi (referansa göre konum, double)
        std::vector<Geometry::DVec3> skipped; // çalışma anı: son tutulan noktadan bu yana atlanan noktalar
        Geometry::DVec3 head;               // çalışma anı: son konum (referansa göre)
        bool hasHead = false;
    };

    // Yörünge çizgisi: nesnenin baskın çekiciye (etki alanının sahibi; CelestialFrame::OrbitStateAbout) göre anlık
    // (oskülatör) Kepler koniği. Konum ve eylemsiz hızdan e, h, p bulunur; koni çevre düzleminde (perifokal) örneklenir
    // (Curtis, "Orbital Mechanics for Engineering Students", 3. bs., §2.6–2.10 ve Alg. 4.2). Elips eksantrik anomaliye
    // göre eşit aralıkla (yeriberi yakınında sık), hiperbol etki alanı içinde kalan kolu kadar çizilir. Dönen sahne
    // çerçevesinde çizilen koni o anki eylemsiz yörüngedir (çerçeve döndükçe yavaşça döner; iz ise yüzeye göre yoldur).
    struct OrbitLineComponent
    {
        float color[4] = { 0.45f, 0.8f, 1.0f, 0.6f };
        int segments = 256;
        double tunnelHalfWidth = 0.0; // m: 0 yalnızca yörünge çizgisi; pozitifse görsel yörünge koridoru da çizilir.
    };

    // Atmosfer (gök cismine bağlı): tek saçılmalı Rayleigh + Mie (Nishita ve ark. 1993, "Display of the Earth Taking
    // into Account Atmospheric Scattering", SIGGRAPH; çizim yapısı O'Neil 2005, GPU Gems 2 böl. 16). Yoğunluk yüksekliğe
    // üstel: ρ(h) = e^(−h/H). Katsayılar deniz seviyesinde (1/m). Varsayılanlar Dünya: Rayleigh βR = (5,802; 13,558;
    // 33,1)·10⁻⁶ (680, 550, 440 nm), H_R = 8 km; Mie βM = 3,996·10⁻⁶ (sönüm 4,40·10⁻⁶), H_M = 1,2 km, g = 0,8 (Bruneton
    // 2017, "A Qualitative and Quantitative Evaluation of 8 Clear Sky Models", TVCG; Hillaire 2020, EGSR). Yükseklik
    // cismin elipsoidine göredir (ekvator ve kutup yarıçapı); cismin +Y ekseni kutuptur.
    struct AtmosphereComponent
    {
        double equatorialRadius = 6378137.0;   // m
        double polarRadius = 6356752.314245;   // m (WGS 84: a (1 − f), 1/f = 298,257223563; Math/Geodesy.h)
        float height = 100000.0f;              // m: atmosferin üst sınırı (yoğunluk orada e⁻¹²)
        float rayleigh[3] = { 5.802e-6f, 13.558e-6f, 33.1e-6f };
        float rayleighHeight = 8000.0f;        // m
        float mieScattering = 3.996e-6f;
        float mieExtinction = 4.40e-6f;
        float mieHeight = 1200.0f;             // m
        float mieG = 0.8f;                     // Cornette–Shanks ileri saçılma
        // Bulut katmanı (isteğe bağlı): eşdikdörtgen örtü haritası (gövde çerçevesi, yüzey renk haritasıyla aynı düzen;
        // değer = katmanın donukluğu α) ve yüzeyden yüksekliği. İnce küresel kabuk: yaklaşık yöntem (PbrShaders.h).
        std::string cloudMap;
        float cloudAltitude = 5000.0f;         // m
        float cloudAlbedo = 0.8f;              // kalın bulut tek saçılma albedosu (Lambert)
    };

    // Motorun sürdüğü uzay aracı (Engine/Vehicle/VehicleController): özellikler dosyaya yazılır; durum (yönelim, açısal
    // hız, yakıt, bağlı katlar) oynatmada kurulur. Bu bileşeni taşıyan araç betik değil, ControlChannel komutuyla yönetilir.
    struct VehicleComponent
    {
        VehicleSpec spec;
        // Çalışma durumu (dosyaya yazılmaz)
        VehicleState state;
        bool initialized = false;
        uint32_t configuration = 0;             // uygulanan StageSpec::after sayısı (takip kamerası yeniden kurulur)
        double appliedForce[3] = { 0, 0, 0 };   // son adımda externalForce'a eklenen itki (N)
        VehicleCommand command;                  // bu karenin etkin komutu (fizik adımlarında sabit)
        double burnEnd = -1.0;                   // fizik saati (s): VehicleCommand::burnTime'ın sonu; −1 sınır yok
        // Yönelim tutma (pilotsuz araç, ör. kenetlenme hedefi): LVLH çerçevesine göre ilk yönelimi korur (dosyada
        // "attitudehold lvlh"). Çalışma durumu: LVLH'ye göre yönelim, kare başındaki referans ve dönme hızı.
        bool holdLvlh = false;
        // Gösterge yerleşimi (Runtime/UI/HudDock; dosyada "hud left a,b right c,d"): ekranın sol ve sağ kenarına yukarıdan
        // aşağı dizilecek göstergelerin adları. Boşsa arayüzün varsayılanı. Araç türüne göre seçilir (roket, drone, uçak).
        std::vector<std::string> hudLeft, hudRight;
        bool holdCaptured = false;
        double holdBodyToLvlh[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
        double holdReference[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
        double holdRate[3] = { 0, 0, 0 };        // referansın dünya ekseninde açısal hızı (r × v / |r|²)
        double holdTime = 0.0;
        // Sert kenetlenme: bu araç matedTo'ya bağlı; onun gövde ekseninde konum ve yönelimi sabit.
        EntityId matedTo = InvalidEntity;
        double mateOffset[3] = { 0, 0, 0 };
        double mateRotation[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
        double mateMass = 0.0, mateInertia[3] = { 0, 0, 0 };   // taşıyıcıya eklenen (ayrılınca geri alınır)
        bool dockArmed = true;
        AirData air;                             // son fizik adımındaki hava verisi (StandardAtmosphere.h)
        // Otonom tırmanma programı (AscentGuidance.h; dosyada "ascent …"): pilotlu araçta sahne başlarken güdüm açılır.
        std::optional<AscentProgram> ascent;
        // Otonom apsis manevraları (ApsisManeuver.h; dosyada "apsisprogram …" ve sıralı "apsisburn …"): sahne başında açılır.
        std::optional<ManeuverProgram> maneuvers;
        // Giriş koridoru hedeflemesi (EntryTargeting.h; dosyada "entryprogram …"): sahne başında açılır.
        std::optional<EntryProgram> entry;
        std::vector<FreeStageState> freeStages;  // ayrılmış, serbest uçuştaki katlar (VehicleDynamics::FreeStageStep)
        // RCS eyleyicilerinin itici varlıkları (spec.rcs sırası; VehicleController sahne başında kurar).
        std::vector<EntityId> rcsEntities;
        bool rcsBound = false;
        // Takip kamerası eksenleri (dosyada "chase fx fy fz ux uy uz eğim yan"): verilirse kamera aracın gövdesine göre ileri
        // ekseninin arkasında, yukarı ekseni yönünde `chasePitchDeg`, yan eksen (F × U) yönünde `chaseSideDeg` kadar döndürülmüş
        // durur (ör. Orion: ileri +Y burun, yukarı −Z). Verilmezse eski davranış: gövde −Z'nin yatay izdüşümünün arkası (Ay modülü).
        bool chaseAxes = false;
        float chaseForward[3] = { 0, 0, -1 }, chaseUp[3] = { 0, 1, 0 };
        float chasePitchDeg = 15.0f, chaseSideDeg = 0.0f;
        bool fineControl = false;                // elle kumanda hassas kipte (dönme hızı ve öteleme ölçeği küçük)                   // ayrılınca kapılar ~0,3 m açılana dek yeniden yakalama yok
    };

    // Kenetlenme kapısı (IDSS benzeri androjen halka): gövde ekseninde kapı merkezi ve dışa bakan ekseni (m, model
    // ölçeksiz). İki kapı değince yakalama ölçütleri (Engine/Vehicle/VehicleController) denetlenir.
    struct DockingPortComponent
    {
        float position[3] = { 0, 0, 0 };
        float axis[3] = { 0, 1, 0 };
    };

    // Araç içi görünüm (kokpit): gözün gövde eksenlerindeki konumu (m, ölçeksiz) ve bakış/yukarı yönleri (gövde ekseni).
    // Kamera bu noktaya oturur ve araçla birlikte döner; fareyle baş çevrilir (gövdeye göre sapma/yunuslama).
    struct CockpitComponent
    {
        float eye[3] = { 0.0f, 1.0f, 0.0f };
        float forward[3] = { 0.0f, 0.0f, -1.0f };
        float up[3] = { 0.0f, 1.0f, 0.0f };
        float fovDeg = 70.0f;
    };

    // Gezilebilir araç içi (Engine/Vehicle/CabinWalk). Ölçüler kabin çerçevesinde (sağ, yukarı, ileri; m), yönler CockpitComponent'ten.
    // İlk koltuk kaptan koltuğudur: yalnız orada oturan aracı kullanır.
    struct CabinSeat
    {
        std::string name;
        float eye[3] = { 0.0f, 0.0f, 0.0f };     // oturan gözün yeri (sağ, yukarı, ileri)
        float yawDeg = 0.0f;                     // oturunca bakış sapması (+ sola)
        float stand[2] = { 0.0f, 0.0f };         // kalkınca basılan nokta (sağ, ileri)
        float consoleFovDeg = 0.0f;              // > 0: bu koltuktan büyük ekrandaki oyun oynanır; oynarken görüş açısı (°)
    };
    struct CabinArea { float min[2] = { 0.0f, 0.0f }, max[2] = { 0.0f, 0.0f }; };   // yürünebilir dikdörtgen (sağ, ileri)
    enum class CabinLightMode : int { Rgb = 0, Neon, Work, Off, Count };
    // Pilotun görünür karakteri (Vehicle/CabinCrew): çalışma durumu.
    struct CabinCrewState
    {
        bool initialized = false, turning = false;
        float headingDeg = 0.0f;                 // gövdenin yönü (kabin ekseni, + sola)
        float sit = 1.0f;                        // 0 ayakta … 1 oturur
        float phase = 0.0f, breath = 0.0f;       // yürüyüş [0, 1), nefes (rad)
        int poseSeat = 0;                        // son oturulan koltuk (ellerin yeri)
    };
    struct CabinComponent
    {
        float floor = 0.0f;                      // zeminin yüksekliği
        float eyeHeight = 1.62f;                 // ayakta göz yüksekliği
        int lightMode = 0;                       // CabinLightMode
        std::vector<CabinSeat> seats;
        std::vector<CabinArea> areas;
        // Arkadan bakan kamera bu kutunun içinde kalır (sağ, yukarı, ileri; m). min = max: yalnız birinci şahıs.
        float roomMin[3] = { 0.0f, 0.0f, 0.0f }, roomMax[3] = { 0.0f, 0.0f, 0.0f };
        float roomCorner = 0.0f;                 // > 0: eğik köşeler, |sağ| + |yukarı| ≤ roomCorner (sekizgen kesitli kabin)
        // Durum (kaydedilmez)
        int seat = 0;                            // oturulan koltuk; −1 ayakta
        float position[2] = { 0.0f, 0.0f };      // ayakta: zemindeki nokta (sağ, ileri)
        float velocity[2] = { 0.0f, 0.0f };      // m/s
        float eye[3] = { 0.0f, 0.0f, 0.0f };     // yumuşatılmış göz (sağ, yukarı, ileri)
        bool initialized = false;
        float headYawDeg = 0.0f, headPitchDeg = 0.0f;   // başın kabin eksenindeki yönü (+ sola, + yukarı)
        bool thirdPerson = false;                // kabinde pilotun arkasından bakış
        bool headHidden = false;                 // kamera miğferin içinde
        CabinCrewState crew;
        PaddleGame game;                         // büyük ekrandaki oyun (consoleFovDeg'li koltuktan oynanır)
    };
    // Pilotun giysisinin bir parçası: `vehicle` adlı aracın kabinindeki iskelete bağlıdır (Vehicle/CabinCrew).
    struct CrewPartComponent
    {
        std::string vehicle;
        BodyPart part = BodyPart::Hips;
    };

    // İtici (motor ya da tepki denetim iticisi) alevi: bu varlığın mesh'i (koni, tepe +Y) `vehicle` adlı aracın gövdesine
    // bağlanır; ağız gövdede `mount`, egzoz yönü `direction` (gövde ekseni). Düzey 0…1: grup 0 (RCS) Vehicle/Thrusters
    // seçicisinden, diğer gruplar doğrudan ayarlanır. Yalnız görseldir; itkinin kendisini araç dinamiği uygular.
    // Menteşeli eklenti (Vehicle/Appendages): ebeveyn varlığa (ad) bağlı, kinematik sürülen parça: güneş paneli kanadı, anten,
    // kol, kapak. Varlığın kökeni menteşe noktasıdır. Dönüş: ebeveyn · bağlantı · Rot(axis, açı) · Rot(trackAxis, izleme açısı); konum:
    // ebeveyn + ebeveyn dönüşü · pivot. Zincir kurulabilir (ebeveyn başka bir eklenti). Kütle (mass > 0) aracınkine
    // dahildir; açılırken eylemsizliğin değişimi ve gövdeye tepki torku araç dinamiğinde hesaplanır (Appendages::BodyProperties).
    struct AppendageComponent
    {
        std::string parent;
        float pivot[3] = { 0.0f, 0.0f, 0.0f };     // ebeveyn gövde ekseninde (m)
        float mountDeg[3] = { 0.0f, 0.0f, 0.0f };  // bağlantı çerçevesi (ebeveyne göre sabit Euler, Transform ile aynı sıra)
        float axis[3] = { 0.0f, 0.0f, 1.0f };      // menteşe ekseni (bağlantı çerçevesinde, birim)
        float stowedDeg = 0.0f, deployedDeg = 0.0f;
        double deployStart = -1.0;                 // s (sahne zamanı): açılma başlangıcı; < 0 katlı kalır
        double deployDuration = 0.0;               // s
        // Güneş izleme (güneş paneli döndürme mekanizması, SADM): açılma bitince parça trackAxis (menteşeden sonraki
        // eksen) çevresinde, normal'i Güneş'e en yakın olacak açıya trackRateDeg (°/s) hızla döner.
        bool trackSun = false;
        float trackAxis[3] = { 1.0f, 0.0f, 0.0f };
        float normal[3] = { 0.0f, 1.0f, 0.0f };
        float trackRateDeg = 0.0f;
        // Kütle özellikleri (araç dinamiği; Vehicle/Appendages::BodyProperties): kütle (kg, aracın kuru kütlesine dahil),
        // kütle merkezi (parça çerçevesinde, m) ve orada asal eylemsizlik (parça eksenlerinde, kg·m²). Kütle 0 ise parça
        // dinamiğe katılmaz.
        double mass = 0.0;
        float com[3] = { 0.0f, 0.0f, 0.0f };
        float inertia[3] = { 0.0f, 0.0f, 0.0f };
        // Durum (kaydedilmez)
        float angleDeg = 0.0f, trackDeg = 0.0f;
        float trackSpeedDeg = 0.0f;    // son izleme hızı (°/s)
        double trackTime = 0.0;        // trackDeg'in ait olduğu an
        bool initialized = false;
    };

    struct ThrusterComponent
    {
        std::string vehicle;
        float mount[3] = { 0.0f, 0.0f, 0.0f };
        float direction[3] = { 0.0f, -1.0f, 0.0f };
        // RCS dağıtımında torkun referans noktası: aracın kütle merkezi (gövde, m). Moment kolu = mount − pivot.
        float pivot[3] = { 0.0f, 0.0f, 0.0f };
        float radius = 0.05f;       // alev tabanı yarıçapı (m)
        float length = 0.5f;        // tam düzeyde alev boyu (m)
        float minLength = 0.1f;     // düzey 0'a yaklaşırken alev boyu (m)
        int group = 0;              // 0: RCS (komuttan seçilir), 1: ana motor, 2+: serbest
        // Egzoz dumanı (Engine/Effects/ExhaustEffects): egzozdaki katı parçacık kütle oranı; 0 yok (sıvı H₂/O₂),
        // ~0,3 alüminyumlu katı yakıt (Al₂O₃).
        float smoke = 0.0f;
        // Fiziksel itki (Physics/Actuators; dosyada "thrusterforce N κ"): tam düzeydeki itki (N; 0: aracın rcsThruster
        // değeri) ve tepki torkunun itkiye oranı κ (m; pervanede ±k_Q/k_T, nozulda 0).
        float thrust = 0.0f;
        float reactionTorque = 0.0f;
        // Egzoz jeti görünümü (dosyada "thrusterplume"; Effects/RocketPlume, Pbr/PlumeRenderer). Açıksa koni yerine
        // ışın yürütmeli jet çizilir: lüle gaz dinamiği (p₀, ε, γ; çıkış yarıçapı = radius) ve ışıma.
        struct Plume
        {
            bool enabled = false;
            float chamberPressure = 0.0f;   // Pa, tam düzeyde
            float areaRatio = 1.0f;
            float gamma = 1.2f;
            float luminance = 0.0f;         // cd/m²: çıkışta eksenden geçen kirişin ışıklılığı (tam düzey)
            float color[3] = { 1.0f, 1.0f, 1.0f };          // doğrusal, ışıklılığı 1'e oranlı
            float opticalDepth = 0.02f;     // çıkışta eksen kirişinin optik kalınlığı (ince gaz ~0, Al₂O₃ dumanlı > 1)
            float diamonds = 0.0f;          // deniz seviyesinde Mach diski ışıma çarpanı (0: yok)
            float diamondColor[3] = { 1.0f, 0.75f, 0.5f };
        } plume;
        float level = 0.0f;         // çalışma anı düzeyi (kaydedilmez)
        float ambientPressure = 0.0f;   // Pa, aracın bulunduğu yerde dış basınç (çalışma anı, kaydedilmez)
    };

    // Oyun mantığı bileşenleri (davranışı GameplaySystem çalıştırır; yalnızca Oynat sırasında).
    // Oyuncu: girdi yönünde yatay itme kuvveti uygular, yerdeyken zıplama dürtüsü verir, düşerse başlangıca döner.
    // RigidBodyComponent gerektirir; zemin tespiti için ColliderComponent (küre) önerilir.
    struct PlayerControllerComponent
    {
        double moveForce = 40.0;        // N: girdi tam basılıyken yatay itme kuvveti
        double jumpImpulse = 4.0;       // N·s: zıplama dürtüsü (Δv = J / m)
        float respawnHeight = -10.0f;   // m: bu yüksekliğin altına düşerse başlangıç konumuna döner
        bool cameraFollows = true;      // Oynatırken düzenleyici kamerası bu nesneyi izler
        bool enabled = true;
    };

    // Toplanabilir nesne: oyuncunun çarpıştırıcı küresi tetik küresine değince toplanır (nesne etkisizleşir, puan eklenir).
    // Tetik fiziksel bir çarpışma değildir: kuvvet uygulamaz, yalnızca örtüşme sınaması yapılır.
    struct PickupComponent
    {
        int value = 1;
        float radius = 1.0f;            // yerel tetik yarıçapı (dünya = radius × en büyük mutlak ölçek)
    };

    // Tetik bölgesi: eksene hizalı kutu (merkez Transform konumunda, yarı boyutlar × ölçek; dönüş yok sayılır).
    // Hedef nesnenin çarpıştırıcı küresi (yoksa merkez noktası) kutuya girince olay üretir: betiklere OnTriggerEnter,
    // isteğe bağlı olarak görevi kazandırır/kaybettirir. Örtüşme sınaması küre-AABB en yakın nokta yöntemiyle yapılır
    // (Ericson, "Real-Time Collision Detection", 2005, §5.2.5). Fiziksel değildir: kuvvet uygulamaz.
    enum class TriggerAction { None, Win, Lose, Count };
    const char* TriggerActionName(TriggerAction action);

    struct TriggerComponent
    {
        float halfExtents[3] = { 1.0f, 1.0f, 1.0f };   // yerel yarı boyutlar (dünya = × ölçek)
        std::string target;                            // hedef nesne adı; boş: rijit cismi olan her nesne
        TriggerAction action = TriggerAction::None;
        std::string message;                           // kazanma/kaybetme iletisi
        bool once = true;                              // ilk girişten sonra devre dışı
    };

    // C++ betiği: Scripts klasöründeki betik sınıfının adı (bkz. include/NebulaScript.h). Davranışı ScriptSystem
    // çalıştırır (yalnız Oynat sırasında): OnCreate, her karede OnUpdate (fizikten önce), OnDestroy.
    struct ScriptComponent
    {
        std::string className;
        bool enabled = true;
    };

    // Fiziksel malzeme (bkz. Assets/PhysicalMaterial.h): nesnenin yapıldığı madde. Atanmışsa
    //  - rijit cismin kütlesi m = ρ V (massFromVolume açıksa; V: fizik modelinin hacmi),
    //  - çarpıştırıcının sürtünme μ ve sekme e katsayıları
    // malzemeden türetilir (UpdatePhysicalMaterials her karede eşitler; elle girilen değerin yerine geçer).
    struct PhysicsMaterialComponent
    {
        std::string material = "abs";   // malzeme kimliği
        bool massFromVolume = true;
    };

    struct Entity
    {
        EntityId id = InvalidEntity;
        std::string name;
        bool active = true;
        TransformComponent transform;
        std::optional<MeshRendererComponent> meshRenderer;
        std::optional<RotatorComponent> rotator;
        std::optional<RigidBodyComponent> rigidBody;
        std::optional<ColliderComponent> collider;
        std::optional<RockFieldComponent> rockField;
        std::optional<TrailComponent> trail;
        std::optional<OrbitLineComponent> orbitLine;
        std::optional<AtmosphereComponent> atmosphere;
        std::optional<CockpitComponent> cockpit;
        std::optional<CabinComponent> cabin;
        std::optional<CrewPartComponent> crewPart;
        std::optional<VehicleComponent> vehicle;
        std::optional<DockingPortComponent> dockingPort;
        std::optional<ThrusterComponent> thruster;
        std::optional<AppendageComponent> appendage;
        std::optional<PlayerControllerComponent> playerController;
        std::optional<PickupComponent> pickup;
        std::optional<TriggerComponent> trigger;
        std::optional<ScriptComponent> script;
        std::optional<LightComponent> light;
        std::optional<PhysicsMaterialComponent> physicsMaterial;
        std::optional<MarkerComponent> marker;
        std::optional<CelestialBodyComponent> celestial;
        std::optional<CombatComponent> combat;
    };

    // Varlığın lambası şu an yanıyor mu (yanıp sönen ışık sönükse lamba mesh'i de çizilmez)?
    inline bool LampLit(const Entity& e) { return !e.light || e.light->lit; }
    // Ekranda görünen ad: işaret etiketi (yoksa varlık adı); araçta bağlı katlara göre (VehicleDynamics::StackLabel).
    inline std::string DisplayName(const Entity& e)
    {
        const std::string& base = e.marker && !e.marker->label.empty() ? e.marker->label : e.name;
        return e.vehicle ? VehicleDynamics::StackLabel(e.vehicle->spec, e.vehicle->state, base) : base;
    }

    // Simülasyon modu: sahnenin fiziğinin hangi yöntemle çözüleceği.
    //  - Physics (fizik modu): yalnızca fizik yasaları. Hız-Verlet, olay güdümlü kesin çarpışma zamanı,
    //    Newton çarpma yasası; enerji ve momentum hesabı tutulur. Yaklaşık yöntem kullanılmaz.
    //  - Game (oyun modu): oyun motorlarının hız/kararlılık için kullandığı yaklaşık yöntemler
    //    (yarı örtük Euler, ayrık çarpışma tespiti, ardışık dürtüler, Baumgarte konum düzeltmesi, sürtünme).
    enum class SimulationMode { Physics, Game, Count };
    const char* SimulationModeName(SimulationMode mode);

    // Sahnenin dünya ayarları (Unreal "World Settings" / Unity "Lighting + Physics" karşılığı).
    struct SceneEnvironment
    {
        // Ortam
        float background[3] = { 0.015f, 0.02f, 0.035f };   // sRGB
        bool showGrid = true;
        float gridHeight = -1.0f;                          // m
        bool gridFollowsCamera = true;                     // ızgara kamera hedefinin altında kalır (çizgiler dünyaya sabit)
        bool showSelectionAxes = true;

        // Aydınlatma ("Gerçekçi (PBR)" görünüm modu)
        float sunAzimuthDeg = 35.0f;                       // +Z'den +X'e doğru
        float sunElevationDeg = 50.0f;                     // ufkun üstünde
        // Ay ışığı (gök çerçeveli sahnede CelestialFrame doldurur): yön ve Güneş'e göre aydınlık oranı E_Ay / E_Güneş
        // (0: kapalı). Evre: Allen (1973) kadir–evre bağıntısı, Krisciunas & Schaefer (1991).
        float moonAzimuthDeg = 0.0f;
        float moonElevationDeg = -90.0f;
        float moonIlluminanceRatio = 0.0f;
        float sunColor[3] = { 1.0f, 0.96f, 0.90f };        // sRGB
        float sunIntensity = 3.0f;
        // Fotometrik ölçek: güneş şiddetinin karşılığı olan aydınlık (lx, güneşe dik yüzeyde, atmosfer dışında). Sahne
        // ışıklılığı × (sunIlluminanceLux / sunIntensity) = cd/m². Kamera ve göz algılayıcıları (PostProcessChain) bununla
        // fiziksel pozlama yapar. 0: bilinmiyor → 100 000 lx varsayılır (açık gün; YAKLAŞIK).
        float sunIlluminanceLux = 0.0f;
        float LuminanceScale() const { return (sunIlluminanceLux > 0.0f ? sunIlluminanceLux : 100000.0f) / (sunIntensity > 0.0f ? sunIntensity : 1.0f); }
        bool shadows = true;
        int shadowMapSize = 2048;
        float shadowDistance = 30.0f;                      // m
        // YAKLAŞIK YÖNTEM: yarıküre ortam ışığı (gök / zemin); IBL yerine.
        float skyColor[3] = { 0.55f, 0.65f, 0.85f };       // sRGB
        float groundColor[3] = { 0.30f, 0.26f, 0.22f };
        float ambientIntensity = 0.5f;
        // Gezegenden yansıyan ışık ("planetshine" satırı): çerçeve cisminin ortalama yansıtabilirliği (Dünya Bond ~0,3); 0: kapalı.
        // YAKLAŞIK YÖNTEM: gezegen diski tek yönden gelen ışık sayılır (Rendering/PbrSceneRenderer).
        float planetshine = 0.0f;
        float fogDensity = 0.0f;                           // 1/m; 0: kapalı
        float fogColor[3] = { 0.6f, 0.68f, 0.8f };
        // Yıldızlı gök (gerçek katalog; StarField.h). Atmosfersiz gökler için.
        bool stars = false;
        float starExposureEV = 0.0f;                       // yalnız yıldızlara ek pozlama; 0: Güneş ile aynı fiziksel ölçek
        float starPoleRaDeg = 0.0f;                        // gök cisminin kuzey dönme kutbu, J2000 (Dünya 0/90; Ay 269,9949/66,5392)
        float starPoleDecDeg = 90.0f;
        float starLatitudeDeg = 0.0f;                      // gözlemcinin enlemi
        float starLocalAngleDeg = 0.0f;                    // yerel meridyenin kutup düğümünden açısı (yerel yıldız zamanı)
        std::string starCatalog = "Assets/Sky/bsc5_stars.csv";
        // Gök arka planı (sönük yıldızlar + Samanyolu; StarField.h): J2000 eşdikdörtgen Radiance HDR, içerik köküne göreli.
        // Boş: yok. Parlaklık kuzey gök kutbundaki tümleşik yıldız ışığına (V mag/arcsec²) kalibre edilir.
        std::string starBackground;
        float starBackgroundNcpMag = 23.28f;
        // Otomatik pozlama (göz uyumu; PostProcessChain): sahnenin ışıklılığına göre pozlama kendiliğinden ayarlanır.
        // Gece şehir ışıkları gibi gündüzden 10⁵ kat sönük kaynaklar ancak böyle görünür. exposureKey: orta gri.
        bool autoExposure = false;
        float exposureKey = 0.18f;
        // Pozlama dengelemesi (EV; fotoğraf makinesindeki ±EV): ölçülen pozlama 2^EV ile çarpılır, oyuncu ayarının üstüne biner.
        // Gelen ışık ölçümü (ISO 2720) beyaz yüzeyi orta griye göre yerleştirir; siyah uzay önünde koyu kalan sahne burada açılır.
        float exposureCompensationEV = 0.0f;
        // Ölçüm: merkez ağırlıklı (σ, kısa kenara göre) ve yüzdelik penceresi [düşük, yüksek] (UE4 histogram pozlaması:
        // en karanlık ve en parlak uçlar ölçüme girmez). Varsayılan: ortalama ölçüm, bütün pikseller.
        bool exposureCenterWeighted = false;
        float exposureCenterSigma = 0.25f;
        float exposureLowPercent = 0.0f, exposureHighPercent = 1.0f;

        // Fizik
        SimulationMode mode = SimulationMode::Physics;
        double gravity[3] = { 0.0, -9.80665, 0.0 };        // m/s²; standart yerçekimi ivmesi g_n (3. CGPM, 1901)
        bool mutualGravity = true;                         // cisimler arası Newton kütleçekimi
        // Serbest düşen referans çerçevesi (boş: eylemsiz çerçeve). Sahne bir gök cismine bağlıysa (ör. Ay merkezli) ve o
        // cisim kinematikse, çerçeve diğer cisimlerin çekimiyle serbest düşer: her dinamik cisme −a_ref eklenir
        // (a_ref: referans cisminin merkezindeki çekim ivmesi). Kalan, üçüncü cisim (gelgit) ivmesidir (Curtis, "Orbital
        // Mechanics for Engineering Students", §10.10; Montenbruck & Gill, "Satellite Orbits", §3.2).
        std::string gravityFrame;
        // Gök çerçevesi (Physics/CelestialFrame.h): sahne, gravityFrame cisminin yüzeyindeki (siteLatitude, siteLongitude)
        // noktasına bağlı yerel ufuk çerçevesidir (+X doğu, +Y başucu, +Z güney) ve cisimle birlikte döner. Her karede
        // epochJd + t/86400 anına göre gök cisimleri, Güneş yönü ve yıldızlar efemeristen konur; fiziğe dönen çerçevenin
        // eylemsizlik ivmeleri eklenir.
        bool celestialFrame = false;
        double epochJd = 2451545.0;                        // sahne t = 0 anı (Jülyen günü, TT ≈ UT)
        double siteLatitudeDeg = 0.0, siteLongitudeDeg = 0.0;
        // Çerçeve cismi (Physics/Ephemeris.h Body sırası: 3 Dünya, 4 Ay) ve eksen türü: dönen (cisme bağlı yerel ufuk,
        // IAU dönme modeliyle) ya da dönmeyen (eksenler epochJd anındaki yerel ufukta sabit, eylemsiz yönelim; ω = 0).
        int frameBody = 4;
        bool frameRotating = true;
        // Çalışma anı (CelestialFrame yazar, kaydedilmez): çerçevenin eylemsize göre açısal hızı (rad/s) ve ivmesi
        // (rad/s²), sahne eksenlerinde. Sıfırdan farklıysa PhysicsWorld dönen çerçeve ivmelerini uygular.
        double frameOmega[3] = { 0.0, 0.0, 0.0 };
        double frameOmegaDot[3] = { 0.0, 0.0, 0.0 };
        // Gök cisimlerinin konum kaynağı: içerik köküne göreli JPL DE440 kesiti (Physics/EphemerisKernel; "*.neph"). Boş:
        // düşük duyarlıklı formüller (Ay ~0,3°). Yörüngesi formüllerle hesaplanmış sahnede değiştirilmez.
        std::string ephemeris;
        // Basık cisimlerin J2 çekimi (Physics/Oblateness.h). Yalnız gök çerçevesinde ve J2'si bilinen cisimlerde etkilidir.
        // Açıkken kinematik uydular da (ör. ISS) aynı alanda sayısal yayılır (Orbital/SatelliteEphemeris). Varsayılan
        // kapalı: J2'siz kurulmuş sahnelerin yörüngeleri değişmesin.
        bool oblateness = false;
        // Çalışma anı (CelestialFrame yazar, kaydedilmez): J2'li cisimler; kutup yönü sahne eksenlerinde.
        struct OblateBody { EntityId entity = InvalidEntity; double j2 = 0.0, radius = 0.0, pole[3] = { 0.0, 1.0, 0.0 }; };
        std::vector<OblateBody> oblateBodies;
        // Cisimler arası çekim ivmesinin hesaplandığı yer (NBodyGravity.h). GPU: fp64 compute; cihaz desteklemiyorsa CPU.
        ComputeBackend gravityBackend = ComputeBackend::Cpu;
        double orbitPlaneNormal[3] = { 0.0, 1.0, 0.0 };    // gök haritası: yörünge (ekliptik) düzleminin normali, sahne eksenlerinde
        // Karşılaşma tanımı (Engine/Combat/Encounter): dalgalar, korunan varlık, kazanma/kaybetme kuralları; içerik köküne göreli
        // JSON. Boş: yok.
        std::string encounter;
        // Büyük enkaz parçalarının görünümü: bu adlı (etkin olmayan) varlıkların ağı; boyu 1 m sayılır, parçanın boyuyla ölçeklenir.
        // Boş: yassı kutu.
        std::vector<std::string> debrisTemplates;
        double fixedTimeStep = 1.0 / 240.0;                // s
        double timeScale = 1.0;
        int maxSubSteps = 32;                              // kare başına en fazla fizik adımı

        // Fizik modu: Newton'un çarpma katsayısı e (çarpışma sonrası/öncesi bağıl normal hız oranı, Newton 1687).
        // e bir malzeme ÇİFTİNİN özelliğidir; tek nesnelerin değerlerinden türetilemeyeceği için sahne başına verilir.
        // e = 1: tam esnek (kinetik enerji korunur), e = 0: tam esnek olmayan (cisimler ayrılmaz, temas kalır).
        double restitution = 1.0;

        // Oyun modu çözücüsü (yaklaşık yöntem; Catto 2006, "Fast and Simple Physics using Sequential Impulses").
        int solverIterations = 10;
        double baumgarte = 0.2;                            // konum düzeltme oranı β
        double penetrationSlop = 0.005;                    // m: bu kadar iç içe geçmeye izin verilir (titreşimi önler)
        double restitutionThreshold = 1.0;                 // m/s: bundan yavaş çarpışmada sekme yok (Box2D varsayılanı)
    };

    class Scene
    {
    public:
        // Newton kütleçekimi sabiti, CODATA 2018 (Tiesinga ve ark. 2021, Rev. Mod. Phys. 93, 025010).
        static constexpr double GravitationalConstant = 6.67430e-11; // m³ kg⁻¹ s⁻²

        std::string name = "Sahne";
        SceneEnvironment environment;
        EnergyEffects energyEffects;   // çalışma durumu: kurgu silah, kalkan ve patlama görselleri (dosyaya yazılmaz)
        ParticleSystem particles;      // çalışma durumu: duman ve parlama (dosyaya yazılmaz)

        // Döndürülen referans bir sonraki CreateEntity/Destroy çağrısına kadar geçerlidir.
        Entity& CreateEntity(const std::string& entityName);
        // Belirli kimlikle oluşturur (sahne dosyası ve geri al/yinele kimlikleri korur). Kimlik kullanılıyorsa yeni atanır.
        Entity& CreateEntityWithId(const std::string& entityName, EntityId id);
        EntityId Duplicate(EntityId id);
        bool Destroy(EntityId id);
        void Clear();

        Entity* Find(EntityId id);
        const Entity* Find(EntityId id) const;

        std::vector<Entity>& Entities() { return m_entities; }
        const std::vector<Entity>& Entities() const { return m_entities; }

    private:
        std::vector<Entity> m_entities;
        EntityId m_nextId = 1;
    };

    // Animasyon sistemi: Rotator bileşenlerini ilerletir.
    void UpdateRotators(Scene& scene, float deltaSeconds);
    // İz sistemi: TrailComponent noktalarını günceller.
    void UpdateTrails(Scene& scene);
    void ClearTrails(Scene& scene);
    // İzin referans nesnesinin konumu (iz noktaları buna göre saklanır; referans yoksa orijin).
    Geometry::DVec3 TrailReferencePosition(const Scene& scene, const TrailComponent& trail);
    // Dönüşümün dönme matrisi (satır düzeni, gövde → dünya): M = Rz(γ)·Ry(β)·Rx(α), rotationDeg = (α, β, γ).
    void RotationMatrix(const TransformComponent& transform, double m[9]);
}

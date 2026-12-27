#include "EditorPanels.h"

#include "EditorCommands.h"
#include "../Runtime/Assets/ModelLibrary.h"
#include "EntityFactory.h"
#include "../Engine/Assets/ProceduralTextures.h"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace NebulaApp
{
    void HelpMarker(const char* text)
    {
        ImGui::SameLine();
        ImGui::TextDisabled("(?)");
        if (ImGui::BeginItemTooltip())
        {
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 30.0f);
            ImGui::TextUnformatted(text);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }

    std::string MeshDisplayName(const std::string& mesh)
    {
        return ModelLibrary::IsModelMesh(mesh) ? ModelLibrary::DisplayName(mesh) : mesh;
    }

    namespace
    {
        // Mesh seçim listesi: yerleşik şekiller, ardından içe aktarılan modeller; sonda "Model içe aktar...".
        bool MeshCombo(EditorContext& c, std::string& mesh)
        {
            const int current = c.meshes.Find(mesh);
            const std::string preview = current >= 0 ? MeshDisplayName(mesh)
                : (ModelLibrary::IsModelMesh(mesh) ? MeshDisplayName(mesh) + " (yüklenemedi)" : "(bulunamadı)");
            bool changed = false;
            if (!ImGui::BeginCombo("Mesh", preview.c_str(), ImGuiComboFlags_HeightLarge)) return false;
            const size_t builtIn = c.meshes.BuiltInCount();
            for (size_t i = 0; i < c.meshes.Count(); ++i)
            {
                if (i == builtIn) ImGui::SeparatorText("İçe aktarılan modeller");
                const bool selected = static_cast<int>(i) == current;
                if (ImGui::Selectable((MeshDisplayName(c.meshes.Name(i)) + "##" + std::to_string(i)).c_str(), selected))
                {
                    mesh = c.meshes.Name(i);
                    changed = true;
                }
                if (i >= builtIn && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ModelLibrary::PathOf(c.meshes.Name(i)).c_str());
                if (selected) ImGui::SetItemDefaultFocus();
            }
            if (c.importModel)
            {
                ImGui::Separator();
                if (ImGui::Selectable(WithIcon(Icon::Import, "Model içe aktar...").c_str())) c.importModel();
            }
            ImGui::EndCombo();
            return changed;
        }

        void DrawScript(EditorContext& c, Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader(WithIcon(Icon::Code, "Betik (C++)").c_str(), &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::ScriptComponent& sc = *e.script;
                ImGui::Checkbox("Etkin##script", &sc.enabled);
                const bool known = c.scriptClasses &&
                    std::find(c.scriptClasses->begin(), c.scriptClasses->end(), sc.className) != c.scriptClasses->end();
                if (ImGui::BeginCombo("Sınıf", sc.className.empty() ? "(seçilmedi)" : sc.className.c_str()))
                {
                    if (c.scriptClasses)
                        for (const std::string& name : *c.scriptClasses)
                        {
                            const bool selected = name == sc.className;
                            if (ImGui::Selectable(name.c_str(), selected)) sc.className = name;
                            if (selected) ImGui::SetItemDefaultFocus();
                        }
                    if (!c.scriptClasses || c.scriptClasses->empty()) ImGui::TextDisabled("Derlenmiş betik yok: Kod → Derle (Ctrl+B).");
                    if (c.newScript)
                    {
                        ImGui::Separator();
                        if (ImGui::Selectable(WithIcon(Icon::Add, "Yeni betik...").c_str())) c.newScript();
                    }
                    ImGui::EndCombo();
                }
                if (!sc.className.empty() && !known)
                    ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "Bu sınıf yüklü modülde yok (derlenmedi veya adı değişti).");
                if (c.openScriptClass && !sc.className.empty())
                {
                    if (ImGui::Button(WithIcon(Icon::Code, "Kodu aç").c_str())) c.openScriptClass(sc.className);
                    ImGui::SameLine();
                }
                if (c.buildScripts && ImGui::Button(WithIcon(Icon::Build, "Derle").c_str())) c.buildScripts();
                HelpMarker("Betik, Scripts klasöründeki C++ sınıfıdır (Script'ten türer, NEBULA_SCRIPT ile kaydedilir).\n"
                    "Oynat'a basınca OnCreate bir kez, sonra her karede fizikten önce OnUpdate(dt) çalışır.\n"
                    "Kuvvet ve dürtü fiziğe verilir; Durdur sahneyi Oynat anına döndürür.");
            }
            if (!keep) e.script.reset();
        }

        // std::string için ImGui metin kutusu (imgui_stdlib olmadan): sabit tamponla düzenler.
        bool InputString(const char* label, std::string& value)
        {
            char buffer[512];
            std::snprintf(buffer, sizeof(buffer), "%s", value.c_str());
            if (ImGui::InputText(label, buffer, sizeof(buffer)))
            {
                value = buffer;
                return true;
            }
            return false;
        }

        float MeshRadius(EditorContext& c, const Nebula::Entity& e)
        {
            if (!e.meshRenderer) return 0.5f;
            const int index = c.meshes.Find(e.meshRenderer->mesh);
            if (index < 0) return 0.5f;
            const float r = c.meshes.Get(static_cast<size_t>(index), false, c.effects.creaseAngle).bounds.radius;
            const Nebula::Geometry::Vec3& s = e.transform.scale;
            return r * std::max({ std::fabs(s.x), std::fabs(s.y), std::fabs(s.z) });
        }

        void DrawTransform(Nebula::TransformComponent& t)
        {
            if (!ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) return;
            ImGui::DragScalarN("Konum (m)", ImGuiDataType_Double, &t.position.x, 3, 0.01f, nullptr, nullptr, "%.3f");
            ImGui::DragFloat3("Dönüş (°)", &t.rotationDeg.x, 0.5f);
            ImGui::DragFloat3("Ölçek", &t.scale.x, 0.01f, 0.001f, 1000.0f);
            if (ImGui::Button("Transform'u sıfırla")) t = Nebula::TransformComponent{};
        }

        void DrawMaterial(EditorContext& c, Nebula::MeshRendererComponent& mr, const std::vector<Nebula::SurfaceMaterial>* modelMaterials);

        void DrawMeshRenderer(EditorContext& c, Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Mesh Renderer", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::MeshRendererComponent& mr = *e.meshRenderer;
                MeshCombo(c, mr.mesh);
                const int current = c.meshes.Find(mr.mesh);
                if (c.models && ModelLibrary::IsModelMesh(mr.mesh))
                {
                    if (const ModelRecord* r = c.models->Find(mr.mesh))
                    {
                        if (!r->loaded) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "Yüklenemedi: %s", r->error.c_str());
                        else
                        {
                            const Nebula::Geometry::Vec3 size{ r->info.boundsMax.x - r->info.boundsMin.x, r->info.boundsMax.y - r->info.boundsMin.y,
                                r->info.boundsMax.z - r->info.boundsMin.z };
                            ImGui::TextDisabled("%s, %zu parça, boyut %.3g × %.3g × %.3g (dosya birimi)", r->info.format.c_str(), r->info.meshes,
                                size.x, size.y, size.z);
                            if (r->info.skippedPrimitives > 0) ImGui::TextDisabled("%zu üçgen olmayan parça atlandı.", r->info.skippedPrimitives);
                            ImGui::TextDisabled("UV: %s   Normal: %s   Malzeme: %zu%s", r->info.hasUVs ? "var" : "yok (üç düzlemli doku)",
                                r->info.hasNormals ? "dosyadan" : "hesaplanır", r->info.materials.size(),
                                r->info.extractedImages > 0 ? ("   Çıkarılan doku: " + std::to_string(r->info.extractedImages)).c_str() : "");
                            for (const std::string& w : r->info.warnings) ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.35f, 1.0f), "! %s", w.c_str());
                        }
                        ImGui::TextDisabled("%s", r->path.c_str());
                    }
                }
                ImGui::Checkbox("Görünür", &mr.visible);
                ImGui::SameLine();
                ImGui::Checkbox("Kendi rengi", &mr.useColor);
                if (mr.useColor)
                {
                    ImGui::SameLine();
                    ImGui::ColorEdit3("##color", mr.color, ImGuiColorEditFlags_NoInputs);
                }
                HelpMarker("Kapalıyken Efekt ayarlarındaki ortak çizgi rengi ve renk geçişi kullanılır.");
                if (current >= 0)
                {
                    const PrimitiveEntry& info = c.meshes.Get(static_cast<size_t>(current), c.effects.featureEdges, c.effects.creaseAngle);
                    ImGui::TextDisabled("Köşe: %zu   Üçgen: %zu   Kenar: %zu", info.data.vertices.size(), info.data.triangles.size() / 3,
                        c.effects.featureEdges && !info.data.pointCloud ? info.featureLineCount : info.data.lines.size() / 2);
                    ImGui::TextDisabled("Sınır küresi yarıçapı: %.3f m", MeshRadius(c, e));
                }
                if (current >= 0)
                {
                    const PrimitiveEntry& lit = c.meshes.GetLit(static_cast<size_t>(current));
                    if (lit.mass.valid)
                    {
                        const double volume = Nebula::Geometry::ScaledVolume(lit.mass.volume, e.transform.scale);
                        ImGui::TextDisabled("Hacim: %.5g m³ (kapalı ağ, diverjans teoremi)", volume);
                    }
                    else if (lit.lit)
                    {
                        ImGui::TextDisabled("Açık ağ: hacim tanımsız (%d açık kenar), iki yüzlü çizilir.", lit.mass.openEdges);
                    }
                }
                DrawMaterial(c, mr, current >= 0 ? &c.meshes.Materials(static_cast<size_t>(current)) : nullptr);
            }
            if (!keep) e.meshRenderer.reset();
        }

        // Doku yuvası: yerleşik yordamsal doku listesi, dosya seçimi ve elle yol.
        void TextureSlot(EditorContext& c, const char* label, std::string& path, const char* help)
        {
            ImGui::PushID(label);
            const std::string preview = path.empty() ? std::string("(yok)") : path;
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.55f);
            if (ImGui::BeginCombo("##slot", preview.c_str()))
            {
                if (ImGui::Selectable("(yok)", path.empty())) path.clear();
                ImGui::SeparatorText("Yerleşik");
                for (const std::string& name : Nebula::Assets::ProceduralTextureNames())
                {
                    const std::string full = "builtin:" + name;
                    if (ImGui::Selectable(full.c_str(), path == full)) path = full;
                }
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            if (c.pickTextureFile && ImGui::Button("..."))
            {
                const std::string picked = c.pickTextureFile();
                if (!picked.empty()) path = picked;
            }
            if (c.pickTextureFile && ImGui::IsItemHovered()) ImGui::SetTooltip("Görüntü dosyası seç (PNG, JPEG, TGA, BMP)");
            ImGui::SameLine();
            ImGui::TextUnformatted(label);
            if (help) { ImGui::SameLine(); HelpMarker(help); }
            ImGui::PopID();
        }

        void DrawMaterial(EditorContext& c, Nebula::MeshRendererComponent& mr, const std::vector<Nebula::SurfaceMaterial>* modelMaterials)
        {
            if (!ImGui::TreeNodeEx("Malzeme (PBR, glTF metal-pürüzlülük)", ImGuiTreeNodeFlags_DefaultOpen)) return;
            if (modelMaterials && !modelMaterials->empty())
            {
                ImGui::Checkbox(("Modelin malzemeleri (" + std::to_string(modelMaterials->size()) + ")").c_str(), &mr.useModelMaterials);
                HelpMarker("Açık: içe aktarılan dosyanın malzemeleri (alt mesh başına) kullanılır; dosya yeniden yüklenince güncellenir.\n"
                    "Kapalı: aşağıdaki tek malzeme tüm modele uygulanır.");
                if (mr.useModelMaterials)
                {
                    for (const Nebula::SurfaceMaterial& mm : *modelMaterials)
                    {
                        ImGui::ColorButton(("##mm" + mm.name).c_str(), ImVec4(mm.baseColor[0], mm.baseColor[1], mm.baseColor[2], 1.0f),
                            ImGuiColorEditFlags_NoTooltip, ImVec2(ImGui::GetFontSize(), ImGui::GetFontSize()));
                        ImGui::SameLine();
                        ImGui::TextDisabled("%s  (metallik %.2f, pürüzlülük %.2f%s)", mm.name.c_str(), mm.metallic, mm.roughness,
                            mm.baseColorMap.empty() ? "" : ", dokulu");
                    }
                    if (ImGui::SmallButton("Düzenlemek için ilk malzemeyi kopyala"))
                    {
                        mr.material = modelMaterials->front();
                        mr.useModelMaterials = false;
                    }
                    ImGui::TreePop();
                    return;
                }
            }
            Nebula::SurfaceMaterial& m = mr.material;
            ImGui::ColorEdit4("Taban rengi", m.baseColor, ImGuiColorEditFlags_AlphaBar);
            ImGui::SliderFloat("Metallik", &m.metallic, 0.0f, 1.0f, "%.2f");
            ImGui::SliderFloat("Pürüzlülük", &m.roughness, 0.0f, 1.0f, "%.2f");
            HelpMarker("Metallik 0: yalıtkan (plastik, taş, ahşap; F0 = 0,04), 1: metal (taban rengi aynasal renk olur).\n"
                "Pürüzlülük, GGX mikro yüzey dağılımının genişliğidir (α = pürüzlülük²).");
            ImGui::ColorEdit3("Yayılım rengi", m.emissive, ImGuiColorEditFlags_NoInputs);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
            ImGui::DragFloat("Şiddet##emissive", &m.emissiveStrength, 0.05f, 0.0f, 100.0f, "%.2f");
            HelpMarker("Kendi ışığını yayan yüzey (ekran, lamba). 1'in üstü HDR'dir; bloom açıksa parlama verir.\n"
                "Yayılım çevreyi aydınlatmaz: ışık kaynağı için Nokta ışık bileşeni ekleyin.");

            ImGui::SeparatorText("Dokular");
            TextureSlot(c, "Taban", m.baseColorMap, "sRGB renk dokusu; taban rengiyle çarpılır.");
            TextureSlot(c, "Metal-pürüzlülük", m.metallicRoughnessMap, "Doğrusal: G = pürüzlülük, B = metallik (glTF). Kaydırıcılarla çarpılır.");
            TextureSlot(c, "Normal", m.normalMap, "Teğet uzayı normal haritası (+Y yeşil yukarı, glTF/OpenGL kuralı).");
            TextureSlot(c, "Örtme (AO)", m.occlusionMap, "Ortam ışığı örtmesi (R kanalı).");
            TextureSlot(c, "Yayılım", m.emissiveMap, "sRGB; yayılım rengiyle çarpılır.");
            TextureSlot(c, "Yüzey ayrıntısı", m.detailMap, "Yakın plan eğim + albedo dokusu (builtin:regolith); dört ölçekte, nesne uzayında eklenir.");
            if (!m.detailMap.empty())
            {
                ImGui::DragFloat("Ayrıntı döşemesi", &m.detailTile, 0.01f, 0.05f, 100.0f, "%.2f m");
                ImGui::SliderFloat("Ayrıntı eğimi", &m.detailStrength, 0.0f, 2.0f, "%.2f");
            }
            {
                char buf[512];
                std::snprintf(buf, sizeof buf, "%s", m.imagery.c_str());
                if (ImGui::InputText("Kademeli görüntü", buf, sizeof buf)) m.imagery = buf;
                HelpMarker("Yalnız gezegen yüzeyi: pafta piramidi klasörü (pafta.txt + <z>/<x>_<y>.jpg). Her LOD öbeği kendi\n"
                    "çözünürlüğüne uyan düzeyden renk alır; uzaklaştıkça kaba düzeylere geçilir.");
            }
            if (c.textureError)
            {
                const std::string err = c.textureError();
                if (!err.empty()) ImGui::TextColored(ImVec4(1.0f, 0.45f, 0.45f, 1.0f), "%s", err.c_str());
            }
            if (!m.normalMap.empty()) ImGui::SliderFloat("Normal ölçeği", &m.normalScale, 0.0f, 2.0f, "%.2f");
            if (!m.occlusionMap.empty()) ImGui::SliderFloat("Örtme şiddeti", &m.occlusionStrength, 0.0f, 1.0f, "%.2f");
            ImGui::DragFloat("UV ölçeği", &m.uvScale, 0.01f, 0.01f, 100.0f, "%.2f");
            HelpMarker("UV'li modellerde doku koordinatı çarpanı. UV'siz şekillerde (yerleşik primitifler) doku üç düzlemli\n"
                "izdüşümle nesne uzayına yerleştirilir (GPU Gems 3, böl. 1): değer, birim uzunluk başına tekrardır.");
            ImGui::SliderFloat("Alfa kesme", &m.alphaCutoff, 0.0f, 1.0f, "%.2f");
            HelpMarker("0: opak. >0: taban alfası bu eşiğin altındaki pikseller atılır (glTF alphaMode MASK; yaprak, çit).");
            ImGui::Checkbox("İki yüzlü", &m.doubleSided);
            ImGui::Checkbox("Saydam (cam; taban renk alfası)", &m.blend);
            ImGui::SameLine();
            ImGui::Checkbox("Gölge düşürür", &mr.castShadows);
            ImGui::SameLine();
            ImGui::Checkbox("Gölge alır", &mr.receiveShadows);
            if (c.effects.renderMode != RenderMode::Realistic)
                ImGui::TextDisabled("Malzeme \"Gerçekçi (PBR)\" görünüm modunda görünür (Efekt ayarları).");
            ImGui::TreePop();
        }

        void DrawRockField(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Kaya alanı", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::RockFieldComponent& r = *e.rockField;
                const double coverageMin = 0.0, coverageMax = 0.2, sizeMin = 0.02, sizeMax = 5.0;
                ImGui::InputScalar("Tohum", ImGuiDataType_U64, &r.seed);
                ImGui::SliderScalar("Kaplanan alan", ImGuiDataType_Double, &r.coverage, &coverageMin, &coverageMax, "%.3f");
                ImGui::SliderScalar("En küçük çap", ImGuiDataType_Double, &r.minDiameter, &sizeMin, &sizeMax, "%.2f m", ImGuiSliderFlags_Logarithmic);
                ImGui::SliderScalar("En büyük çap", ImGuiDataType_Double, &r.maxDiameter, &sizeMin, &sizeMax, "%.2f m", ImGuiSliderFlags_Logarithmic);
                r.maxDiameter = std::max(r.maxDiameter, r.minDiameter * 1.01);
                HelpMarker("Boy dağılımı: Golombek & Rapp 1997, F(>D) = k e^(−qD). Kayalar yalnız görüntüdür, çarpışmaz: araçları\n"
                    "etkileyecek boydaki (≳ 0,5 m) kayaları çarpıştırıcılı nesne olarak ekleyin. \"planet:\" yüzeyli nesnede çalışır.");
                ImGui::TextDisabled("%zu model, %zu kayasız bölge", r.meshes.size(), r.clearings.size());
            }
            if (!keep) e.rockField.reset();
        }

        void DrawLight(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Nokta ışık", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::LightComponent& l = *e.light;
                ImGui::Checkbox("Açık", &l.enabled);
                ImGui::ColorEdit3("Renk", l.color);
                ImGui::DragFloat("Şiddet", &l.intensity, 0.1f, 0.0f, 10000.0f, "%.2f", ImGuiSliderFlags_Logarithmic);
                ImGui::DragFloat("Menzil", &l.range, 0.05f, 0.1f, 500.0f, "%.2f m");
                HelpMarker("Işınım E = renk × şiddet / d² (ters kare yasası); menzile yaklaşınca yumuşakça sıfıra iner\n"
                    "(Karis 2013). Konum: nesnenin Transform'u. Aynı anda kameraya en yakın 8 ışık kullanılır.\n"
                    "Nokta ışıklar gölge düşürmez (yalnız güneş gölgelidir).");
            }
            if (!keep) e.light.reset();
        }

        void DrawRotator(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Döndürücü (animasyon)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::RotatorComponent& r = *e.rotator;
                ImGui::Checkbox("Etkin", &r.enabled);
                ImGui::DragFloat3("Açısal hız (°/sn)", &r.degreesPerSecond.x, 0.5f, -720.0f, 720.0f);
                HelpMarker("Nesneyi sabit hızla döndüren bir animasyondur; fizik değildir (tork veya eylemsizlik yoktur).\n"
                    "Rijit cismin dönme dinamiği ileride ayrı bir bileşen olarak eklenecek.");
            }
            if (!keep) e.rotator.reset();
        }

        void DrawRigidBody(EditorContext& c, const Nebula::Scene& scene, Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Rijit cisim (fizik)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::RigidBodyComponent& rb = *e.rigidBody;
                const bool derived = e.physicsMaterial && e.physicsMaterial->massFromVolume &&
                    Nebula::ComputePhysicalVolume(e, c.meshVolume).model != Nebula::VolumeModel::None;
                double mass = rb.mass;
                ImGui::BeginDisabled(derived);
                if (ImGui::InputDouble("Kütle (kg)", &mass, 0.0, 0.0, "%.6g")) rb.mass = std::max(mass, 1e-30);
                ImGui::EndDisabled();
                if (derived) HelpMarker("Kütle fiziksel malzemeden türetilir: m = ρ V. Elle girmek için Fiziksel malzeme bölümünde\n"
                    "\"Kütle hacimden\" seçeneğini kapatın.");
                ImGui::DragScalarN("Hız (m/s)", ImGuiDataType_Double, rb.velocity, 3, 0.01f, nullptr, nullptr, "%.4f");
                ImGui::Checkbox("Sahne yerçekimi", &rb.useGravity);
                HelpMarker("Sahne ayarlarındaki düzgün yerçekimi alanı: F = m g.");
                ImGui::Checkbox("Karşılıklı kütleçekimi", &rb.mutualGravity);
                HelpMarker("Bu cisim, bu seçeneği açık olan diğer cisimlerle Newton'un evrensel çekim yasasıyla etkileşir:\n"
                    "F = G m₁ m₂ / r² (çift yönlü; Newton'un 3. yasasıyla momentum korunur).\n"
                    "Günlük kütlelerde (kg mertebesi) bu kuvvet gerçekte de çok küçüktür; etkisi büyük kütlelerde görülür.");
                if (!scene.environment.mutualGravity && rb.mutualGravity)
                    ImGui::TextDisabled("Sahne ayarlarında cisimler arası kütleçekimi kapalı.");
                ImGui::Checkbox("Kinematik", &rb.kinematic);
                HelpMarker("Kinematik cisim kuvvetlerden etkilenmez, verilen hızla sabit hareket eder (oyun kodu veya editör sürer).\n"
                    "Karşılıklı kütleçekimi açıksa diğer cisimleri çekmeye devam eder; bu durumda dış iş yapıldığı için\n"
                    "toplam enerji korunmaz.");

                {
                    const bool gameMode = scene.environment.mode == Nebula::SimulationMode::Game;
                    ImGui::BeginDisabled(!gameMode);
                    double drag = rb.drag;
                    if (ImGui::InputDouble("Hava direnci k (kg/m)", &drag, 0.01, 0.1, "%.4g")) rb.drag = std::max(drag, 0.0);
                    ImGui::EndDisabled();
                    HelpMarker("Karesel sürükleme (Newton'un direnç yasası): F = -k |v| v, k = ½ ρ C_d A.\n"
                        "Örnek: 25 cm yarıçaplı top, havada (ρ = 1,2 kg/m³, C_d = 0,47): k ≈ 0,055 kg/m.\n"
                        "Yalnızca oyun modunda uygulanır (yaklaşık yöntem: adım başındaki hızla hesaplanır). Fizik modunda\n"
                        "hıza bağlı kuvvet kesin çarpışma zamanı hesabının sabit ivme varsayımını bozacağı için kullanılmaz.");
                    const double* f = rb.externalForce;
                    if (f[0] != 0.0 || f[1] != 0.0 || f[2] != 0.0)
                        ImGui::TextDisabled("Dış kuvvet (oyun kodu): %.3g, %.3g, %.3g N", f[0], f[1], f[2]);
                }
                const double v2 = rb.velocity[0] * rb.velocity[0] + rb.velocity[1] * rb.velocity[1] + rb.velocity[2] * rb.velocity[2];
                ImGui::TextDisabled("|v| = %.4g m/s   K = %.4g J   |p| = %.4g kg m/s", std::sqrt(v2), 0.5 * rb.mass * v2, rb.mass * std::sqrt(v2));
                if (ImGui::Button("Hızı sıfırla")) rb.velocity[0] = rb.velocity[1] = rb.velocity[2] = 0.0;
                if (!e.collider) ImGui::TextDisabled("Çarpıştırıcı yok: diğer cisimlerin içinden geçer.");
                ImGui::TextDisabled("Dönme dinamiği henüz modellenmez (öteleme).");
            }
            if (!keep) e.rigidBody.reset();
        }

        void DrawCollider(EditorContext& c, const Nebula::Scene& scene, Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Çarpıştırıcı", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::ColliderComponent& col = *e.collider;
                if (ImGui::BeginCombo("Şekil", Nebula::ColliderShapeName(col.shape)))
                {
                    for (int i = 0; i < static_cast<int>(Nebula::ColliderShape::Count); ++i)
                    {
                        const auto shape = static_cast<Nebula::ColliderShape>(i);
                        if (ImGui::Selectable(Nebula::ColliderShapeName(shape), col.shape == shape)) col.shape = shape;
                    }
                    ImGui::EndCombo();
                }
                if (col.shape == Nebula::ColliderShape::Sphere)
                {
                    ImGui::DragFloat("Yarıçap (yerel)", &col.radius, 0.005f, 0.0001f, 1000.0f, "%.4f");
                    const Nebula::Geometry::Vec3& s = e.transform.scale;
                    const float world = col.radius * std::max({ std::fabs(s.x), std::fabs(s.y), std::fabs(s.z) });
                    ImGui::TextDisabled("Dünya yarıçapı: %.4f m (yarıçap × en büyük ölçek)", world);
                    if (e.meshRenderer && ImGui::SmallButton("Mesh'e uydur"))
                    {
                        const int index = c.meshes.Find(e.meshRenderer->mesh);
                        if (index >= 0) col.radius = c.meshes.Get(static_cast<size_t>(index), false, c.effects.creaseAngle).bounds.radius;
                    }
                    HelpMarker("Küre kesin geometridir. Mesh çokyüzlü bir yaklaşımsa (ör. Ico Sphere) köşeleri küre üzerindedir,\n"
                        "yüzleri biraz içeride kalır: çarpışma kürenin kendisiyle hesaplanır.");
                    if (!col.craters.empty())
                    {
                        ImGui::Text("Kraterler: %zu", col.craters.size());
                        HelpMarker("Yüzeye oyulmuş basit kraterler (Pike 1977 profili). Çarpışma, temas ve ışın bu yüzeyle hesaplanır;\n"
                            "\"planet:<nesne adı>\" (bütün küre, LOD) ve \"terrain:<nesne adı>\" mesh'leri aynı yüzeyi çizer.");
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Kraterleri kaldır")) col.craters.clear();
                    }
                    if (!col.reliefMap.empty())
                    {
                        ImGui::Text("Topoğrafya: %s", col.reliefMap.c_str());
                        ImGui::TextDisabled("yarıçap = %.1f m + %.3g m × değer", col.reliefBase, col.reliefScale);
                        HelpMarker("Ölçülmüş yükseklik haritası (eşdikdörtgen, 16 bit), bikübik örneklenir; kraterler üstüne eklenir.");
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Topoğrafyayı kaldır")) { col.reliefMap.clear(); col.reliefPatch.clear(); }
                        if (!col.reliefPatch.empty())
                        {
                            ImGui::Text("Bölgesel topoğrafya: %s", col.reliefPatch.c_str());
                            ImGui::TextDisabled("boylam %.2f … %.2f°, enlem %.2f … %.2f°", col.reliefPatchWindow[0], col.reliefPatchWindow[2],
                                col.reliefPatchWindow[1], col.reliefPatchWindow[3]);
                            ImGui::SameLine();
                            if (ImGui::SmallButton("Bölgeyi kaldır")) col.reliefPatch.clear();
                        }
                    }
                }
                else
                {
                    ImGui::TextDisabled("Transform konumundan geçen sonsuz düzlem; normal yerel +Y.");
                    ImGui::TextDisabled("Düzlem her zaman durağandır (sonsuz kütle).");
                }

                const bool gameMode = scene.environment.mode == Nebula::SimulationMode::Game;
                ImGui::SeparatorText(gameMode ? "Malzeme (oyun modu)" : "Malzeme");
                ImGui::BeginDisabled(!gameMode || e.physicsMaterial.has_value());
                const double zero = 0.0, one = 1.0, two = 2.0;
                ImGui::SliderScalar("Sekme e", ImGuiDataType_Double, &col.restitution, &zero, &one, "%.2f");
                ImGui::SliderScalar("Sürtünme μ", ImGuiDataType_Double, &col.friction, &zero, &two, "%.2f");
                ImGui::EndDisabled();
                if (!gameMode)
                    HelpMarker("Fizik modunda çarpma katsayısı bir malzeme ÇİFTİNİN özelliğidir ve Sahne ayarlarında verilir.\n"
                        "Küreler pürüzsüzdür (sürtünmesiz): sürtünme dönme dinamiği gerektirir.");
                else
                    HelpMarker("Oyun modu (yaklaşık yöntem): çift değeri Box2D kuralıyla karışır:\n"
                        "e = max(e₁, e₂), μ = √(μ₁ μ₂). Sürtünme dönmeyen cisme uygulanır.");
                if (e.physicsMaterial) ImGui::TextDisabled("e ve μ fiziksel malzemeden gelir.");
                if (!e.rigidBody) ImGui::TextDisabled("Rijit cisim yok: durağan engel.");
            }
            if (!keep) e.collider.reset();
        }

        void DrawPhysicsMaterial(EditorContext& c, Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Fiziksel malzeme", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::PhysicsMaterialComponent& pm = *e.physicsMaterial;
                const Nebula::PhysicalMaterialDatabase& db = c.physicalMaterials ? *c.physicalMaterials : Nebula::PhysicalMaterialDatabase::BuiltIn();
                const Nebula::PhysicalMaterial* m = db.Find(pm.material);
                if (ImGui::BeginCombo("Malzeme", m ? m->name.c_str() : pm.material.c_str()))
                {
                    for (const Nebula::PhysicalMaterial& candidate : db.All())
                    {
                        if (ImGui::Selectable(candidate.name.c_str(), &candidate == m)) pm.material = candidate.id;
                        if (ImGui::IsItemHovered())
                            ImGui::SetTooltip("ρ = %.0f kg/m³, μ = %.2f, e = %.2f\n%s", candidate.density, candidate.friction, candidate.restitution,
                                candidate.source.c_str());
                    }
                    ImGui::EndCombo();
                }
                m = db.Find(pm.material);
                if (!m)
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "Bilinmeyen malzeme: %s", pm.material.c_str());
                }
                else
                {
                    ImGui::TextDisabled("Yoğunluk ρ = %.0f kg/m³   μ = %.2f   e = %.2f", m->density, m->friction, m->restitution);
                    HelpMarker(m->source.c_str());
                    ImGui::Checkbox("Kütle hacimden (m = ρ V)", &pm.massFromVolume);
                    const Nebula::PhysicalVolume v = Nebula::ComputePhysicalVolume(e, c.meshVolume);
                    if (v.model == Nebula::VolumeModel::None)
                        ImGui::TextDisabled("Hacim tanımsız (açık mesh, çarpıştırıcı küre yok): kütle elle girilir.");
                    else
                        ImGui::TextDisabled("V = %.6g m³ (%s)   ρV = %.6g kg", v.volume, Nebula::VolumeModelName(v.model), m->density * v.volume);
                    if (!e.rigidBody) ImGui::TextDisabled("Rijit cisim yok: kütle kullanılmaz (durağan).");
                    if (e.meshRenderer && ImGui::Button("Malzemenin görünümünü uygula")) Nebula::ApplyMaterialLook(e, *m);
                    HelpMarker("Mesh Renderer'ın PBR malzemesini bu maddenin önerilen görünümüyle değiştirir\n"
                        "(metallerde Real-Time Rendering Tablo 9.2'deki F0 değerleri).");
                }
            }
            if (!keep) e.physicsMaterial.reset();
        }

        void DrawTrail(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("İz (yörünge çizgisi)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::TrailComponent& t = *e.trail;
                ImGui::SliderInt("Nokta sayısı", &t.maxPoints, 16, 8000);
                ImGui::SliderFloat("Nokta aralığı", &t.minSpacing, 0.001f, 1.0f, "%.3f m", ImGuiSliderFlags_Logarithmic);
                ImGui::SliderFloat("Eğrilik toleransı", &t.curveTolerance, 0.0f, 1e-3f, "%.1e", ImGuiSliderFlags_Logarithmic);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Göreli sapma sınırı (ε = tolerans × referansa uzaklık); 0: yalnız nokta aralığı");
                char reference[128] = {};
                t.reference.copy(reference, sizeof(reference) - 1);
                if (ImGui::InputText("Referans nesne", reference, sizeof(reference)))
                {
                    t.reference = reference;
                    t.points.clear();
                    t.skipped.clear();
                    t.hasHead = false;
                }
                ImGui::ColorEdit4("Renk", t.color, ImGuiColorEditFlags_NoInputs);
                ImGui::SameLine();
                if (ImGui::Button("Temizle")) { t.points.clear(); t.skipped.clear(); t.hasHead = false; }
                ImGui::TextDisabled("%zu nokta", t.points.size());
            }
            if (!keep) e.trail.reset();
        }

        void DrawAtmosphere(EditorContext& c, Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Atmosfer (Rayleigh + Mie)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::AtmosphereComponent& a = *e.atmosphere;
                ImGui::InputDouble("Ekvator yarıçapı (m)", &a.equatorialRadius, 0.0, 0.0, "%.0f");
                ImGui::InputDouble("Kutup yarıçapı (m)", &a.polarRadius, 0.0, 0.0, "%.0f");
                ImGui::DragFloat("Üst sınır (m)", &a.height, 100.0f, 1000.0f, 1.0e6f, "%.0f");
                ImGui::InputFloat3("Rayleigh βR (1/m)", a.rayleigh, "%.3e");
                ImGui::DragFloat("Rayleigh ölçek yüksekliği (m)", &a.rayleighHeight, 10.0f, 100.0f, 1.0e5f, "%.0f");
                ImGui::InputFloat("Mie saçılma (1/m)", &a.mieScattering, 0.0f, 0.0f, "%.3e");
                ImGui::InputFloat("Mie sönüm (1/m)", &a.mieExtinction, 0.0f, 0.0f, "%.3e");
                ImGui::DragFloat("Mie ölçek yüksekliği (m)", &a.mieHeight, 10.0f, 10.0f, 1.0e5f, "%.0f");
                ImGui::SliderFloat("Mie g", &a.mieG, 0.0f, 0.99f);
                ImGui::TextDisabled("Tek saçılma (Nishita 1993); cismin +Y ekseni kutup");
                ImGui::SeparatorText("Bulut katmanı");
                TextureSlot(c, "Bulut örtüsü", a.cloudMap, "Eşdikdörtgen örtü haritası (gövde çerçevesi, yüzey renk haritasıyla\n"
                    "aynı düzen); değer katmanın donukluğu. İnce küresel kabuk (yaklaşık yöntem).");
                ImGui::DragFloat("Bulut yüksekliği (m)", &a.cloudAltitude, 50.0f, 0.0f, 20000.0f, "%.0f");
                ImGui::SliderFloat("Bulut albedosu", &a.cloudAlbedo, 0.0f, 1.0f);
            }
            if (!keep) e.atmosphere.reset();
        }

        void DrawOrbitLine(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Yörünge çizgisi (anlık koni)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::OrbitLineComponent& o = *e.orbitLine;
                ImGui::ColorEdit4("Renk##orbit", o.color, ImGuiColorEditFlags_NoInputs);
                ImGui::SliderInt("Parça sayısı", &o.segments, 32, 2048);
                ImGui::TextDisabled("Gök çerçevesinde baskın çekiciye göre çizilir");
            }
            if (!keep) e.orbitLine.reset();
        }

        void DrawCockpit(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Kokpit (araç içi görünüm)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::CockpitComponent& c = *e.cockpit;
                ImGui::DragFloat3("Göz (gövde, m)", c.eye, 0.01f);
                ImGui::DragFloat3("Bakış yönü", c.forward, 0.01f, -1.0f, 1.0f);
                ImGui::DragFloat3("Yukarı yönü", c.up, 0.01f, -1.0f, 1.0f);
                ImGui::SliderFloat("Görüş açısı (°)", &c.fovDeg, 30.0f, 110.0f);
                ImGui::TextDisabled("Oynat'ta V: kokpit / takip kamerası");
            }
            if (!keep) e.cockpit.reset();
        }

        void DrawCabin(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Kabin (içinde gezilir)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::CabinComponent& c = *e.cabin;
                ImGui::DragFloat("Zemin yüksekliği (m)", &c.floor, 0.01f);
                ImGui::DragFloat("Göz yüksekliği (m)", &c.eyeHeight, 0.01f, 0.3f, 2.5f);
                ImGui::Combo("Işık", &c.lightMode, "RGB\0neon\0çalışma\0kapalı\0");
                int remove = -1;
                for (size_t i = 0; i < c.seats.size(); ++i)
                {
                    Nebula::CabinSeat& s = c.seats[i];
                    ImGui::PushID(static_cast<int>(i));
                    ImGui::SeparatorText(i == 0 ? "Kaptan koltuğu" : "Koltuk");
                    char name[64];
                    strncpy_s(name, s.name.c_str(), _TRUNCATE);
                    if (ImGui::InputText("Ad##seat", name, sizeof name)) s.name = name;
                    ImGui::DragFloat3("Göz (sağ, yukarı, ileri)", s.eye, 0.01f);
                    ImGui::DragFloat("Bakış (° sola)", &s.yawDeg, 1.0f, -180.0f, 180.0f);
                    ImGui::DragFloat2("Kalkınca (sağ, ileri)", s.stand, 0.01f);
                    if (ImGui::SmallButton("Sil")) remove = static_cast<int>(i);
                    ImGui::PopID();
                }
                if (remove >= 0) { c.seats.erase(c.seats.begin() + remove); c.initialized = false; }
                if (ImGui::Button("Koltuk ekle")) c.seats.emplace_back().name = "Koltuk";
                ImGui::SeparatorText("Yürünebilir alanlar (sağ, ileri)");
                remove = -1;
                for (size_t i = 0; i < c.areas.size(); ++i)
                {
                    ImGui::PushID(1000 + static_cast<int>(i));
                    ImGui::DragFloat2("en küçük", c.areas[i].min, 0.01f);
                    ImGui::DragFloat2("en büyük", c.areas[i].max, 0.01f);
                    if (ImGui::SmallButton("Sil")) remove = static_cast<int>(i);
                    ImGui::PopID();
                }
                if (remove >= 0) c.areas.erase(c.areas.begin() + remove);
                if (ImGui::Button("Alan ekle")) c.areas.push_back({ { -0.5f, -0.5f }, { 0.5f, 0.5f } });
                ImGui::TextDisabled("Kokpit görünümünde K: kalk / otur, L: ışık");
            }
            if (!keep) e.cabin.reset();
        }

        void DrawThruster(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("İtici alevi", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::ThrusterComponent& t = *e.thruster;
                char name[128];
                strncpy_s(name, t.vehicle.c_str(), _TRUNCATE);
                if (ImGui::InputText("Araç (nesne adı)", name, sizeof name)) t.vehicle = name;
                ImGui::DragFloat3("Ağız (gövde, m)", t.mount, 0.01f);
                ImGui::DragFloat3("Egzoz yönü (gövde)", t.direction, 0.01f, -1.0f, 1.0f);
                ImGui::DragFloat3("Kütle merkezi (gövde, m)", t.pivot, 0.01f);
                ImGui::DragFloat("İtki (N, 0: araç RCS değeri)", &t.thrust, 1.0f, 0.0f, 1e7f);
                ImGui::DragFloat("Tepki torku / itki (m)", &t.reactionTorque, 0.001f, -1.0f, 1.0f);
                ImGui::DragFloat("Taban yarıçapı (m)", &t.radius, 0.005f, 0.001f, 20.0f);
                ImGui::DragFloat("Tam düzey boyu (m)", &t.length, 0.01f, 0.0f, 200.0f);
                ImGui::DragFloat("En küçük boy (m)", &t.minLength, 0.01f, 0.0f, 200.0f);
                ImGui::SliderInt("Grup (0: RCS, 1: ana motor)", &t.group, 0, 7);
                ImGui::SliderFloat("Egzoz dumanı", &t.smoke, 0.0f, 1.0f);
                HelpMarker("Egzozdaki katı parçacık kütle oranı. 0: dumansız (sıvı H₂/O₂), ~0,3: alüminyumlu katı yakıt (Al₂O₃). Havada iz bırakır, yerde bulut oluşturur.");
                ImGui::TextDisabled("Mesh: koni (tepe +Y). Düzey betikten ya da RCS seçicisinden gelir.");
            }
            if (!keep) e.thruster.reset();
        }

        void DrawMarker(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("HUD işareti (▼)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::MarkerComponent& m = *e.marker;
                InputString("Etiket", m.label);
                ImGui::ColorEdit3("Renk", m.color, ImGuiColorEditFlags_NoInputs);
                ImGui::Checkbox("Uzaklığı göster", &m.showDistance);
                const double zero = 0.0, big = 1e10;
                ImGui::DragScalar("Gerçek yarıçap", ImGuiDataType_Double, &m.bodyRadius, 1000.0, &zero, &big, "%.0f m");
                HelpMarker("Oyunda nesnenin ekrandaki yerine ters üçgen ve etiket çizilir (ekran dışındaysa kenarda ok).\n"
                    "Yarıçap > 0 olan cisimler gök haritasında (M) ayrı boyut ve uzaklık çarpanlarıyla gösterilir.");
            }
            if (!keep) e.marker.reset();
        }

        void DrawPlayerController(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Oyuncu kontrolü (oyun mantığı)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::PlayerControllerComponent& pc = *e.playerController;
                ImGui::Checkbox("Etkin", &pc.enabled);
                ImGui::SameLine();
                ImGui::Checkbox("Kamera izlesin", &pc.cameraFollows);
                double force = pc.moveForce, impulse = pc.jumpImpulse;
                if (ImGui::InputDouble("İtme kuvveti (N)", &force, 1.0, 10.0, "%.4g")) pc.moveForce = std::max(force, 0.0);
                if (ImGui::InputDouble("Zıplama dürtüsü (N·s)", &impulse, 0.1, 1.0, "%.4g")) pc.jumpImpulse = std::max(impulse, 0.0);
                ImGui::DragFloat("Düşme sınırı y (m)", &pc.respawnHeight, 0.1f);
                if (e.rigidBody && e.rigidBody->mass > 0.0)
                {
                    const double m = e.rigidBody->mass;
                    const double g = 9.80665;
                    const double dv = pc.jumpImpulse / m;
                    ImGui::TextDisabled("a = F/m = %.3g m/s²   zıplama Δv = %.3g m/s   yükseklik ≈ v²/2g = %.3g m", pc.moveForce / m, dv, dv * dv / (2.0 * g));
                    if (e.rigidBody->drag > 0.0)
                        ImGui::TextDisabled("Son hız (F = k v²): %.3g m/s", std::sqrt(pc.moveForce / e.rigidBody->drag));
                }
                else
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "Rijit cisim gerekli.");
                }
                if (!e.collider) ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.3f, 1.0f), "Zıplama için küre çarpıştırıcı gerekli (zemin sınaması).");
                HelpMarker("Oynatırken: WASD / ok tuşları kameraya göre itme kuvveti, Boşluk zıplama (yalnız yerdeyken),\n"
                    "Esc durdurur. Kuvvet ve dürtü fiziğe verilir; hareketi fizik çözücüsü hesaplar.\n"
                    "Düşme sınırının altına inen oyuncu başlangıç konumuna döner (oyun kuralı).");
            }
            if (!keep) e.playerController.reset();
        }

        void DrawPickup(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Toplanabilir (oyun mantığı)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::PickupComponent& pk = *e.pickup;
                ImGui::InputInt("Puan", &pk.value);
                ImGui::DragFloat("Tetik yarıçapı (yerel)", &pk.radius, 0.01f, 0.0f, 100.0f, "%.3f");
                const Nebula::Geometry::Vec3& s = e.transform.scale;
                ImGui::TextDisabled("Dünya tetik yarıçapı: %.3f m", pk.radius * std::max({ std::fabs(s.x), std::fabs(s.y), std::fabs(s.z) }));
                HelpMarker("Oyuncunun çarpıştırıcı küresi bu tetik küresine değince nesne toplanır (etkisizleşir) ve puan eklenir.\n"
                    "Tetik bir kuvvet uygulamaz; yalnızca örtüşme sınanır. Durdur'a basınca sahne geri yüklenir.");
            }
            if (!keep) e.pickup.reset();
        }
    }

    namespace
    {
        void DrawTrigger(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Tetik bölgesi (oyun mantığı)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::TriggerComponent& t = *e.trigger;
                ImGui::DragFloat3("Yarı boyutlar (yerel)", t.halfExtents, 0.01f, 0.0f, 1000.0f, "%.2f");
                const Nebula::Geometry::Vec3& sc = e.transform.scale;
                ImGui::TextDisabled("Dünya boyutu: %.2f × %.2f × %.2f m", 2.0f * t.halfExtents[0] * std::fabs(sc.x), 2.0f * t.halfExtents[1] * std::fabs(sc.y),
                    2.0f * t.halfExtents[2] * std::fabs(sc.z));
                InputString("Hedef nesne adı", t.target);
                ImGui::SameLine();
                HelpMarker("Boşsa rijit cismi olan her nesne tetikler.");
                int action = static_cast<int>(t.action);
                if (ImGui::BeginCombo("Eylem", Nebula::TriggerActionName(t.action)))
                {
                    for (int i = 0; i < static_cast<int>(Nebula::TriggerAction::Count); ++i)
                        if (ImGui::Selectable(Nebula::TriggerActionName(static_cast<Nebula::TriggerAction>(i)), action == i))
                            t.action = static_cast<Nebula::TriggerAction>(i);
                    ImGui::EndCombo();
                }
                if (t.action != Nebula::TriggerAction::None) InputString("İleti", t.message);
                ImGui::Checkbox("Yalnız bir kez", &t.once);
                HelpMarker("Hedefin çarpıştırıcı küresi kutuya değince olay üretilir: betiklere OnTriggerEnter, seçiliyse görev sonu.\n"
                    "Kutu eksene hizalıdır (nesnenin dönüşü yok sayılır). Fiziksel değildir: kuvvet uygulamaz.");
            }
            if (!keep) e.trigger.reset();
        }
    }

    Nebula::EntityId InstantiateObject(EditorContext& c, const Nebula::ObjectAsset& asset)
    {
        const Nebula::PhysicalMaterialDatabase& db = c.physicalMaterials ? *c.physicalMaterials : Nebula::PhysicalMaterialDatabase::BuiltIn();
        c.selection.entity = Nebula::ObjectAssetLibrary::Instantiate(c.scene, asset, c.spawnOffset, db, c.meshVolume);
        return c.selection.entity;
    }

    void DrawCreateEntityMenuItems(EditorContext& c)
    {
        if (ImGui::MenuItem("Boş nesne"))
            c.selection.entity = c.scene.CreateEntity("Boş nesne").id;
        if (ImGui::BeginMenu(WithIcon(Icon::Add, "Şekil").c_str()))
        {
            for (size_t i = 0; i < c.meshes.BuiltInCount() && i < c.meshes.Count(); ++i)
                if (ImGui::MenuItem(c.meshes.Name(i).c_str()))
                {
                    const Nebula::ObjectAsset* asset = c.objects ? c.objects->Find("shape_" + Nebula::ObjectAssetLibrary::MakeId(c.meshes.Name(i))) : nullptr;
                    if (asset) InstantiateObject(c, *asset);
                    else c.selection.entity = CreateMeshEntity(c.scene, c.meshes.Name(i), false);
                }
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu(WithIcon(Icon::Model, "3D model").c_str()))
        {
            if (c.importModel && ImGui::MenuItem(WithIcon(Icon::Import, "Dosyadan içe aktar...").c_str(), "Ctrl+I")) c.importModel();
            const size_t builtIn = c.meshes.BuiltInCount();
            if (c.meshes.Count() > builtIn) ImGui::SeparatorText("İçe aktarılanlar");
            for (size_t i = builtIn; i < c.meshes.Count(); ++i)
            {
                if (ImGui::MenuItem((MeshDisplayName(c.meshes.Name(i)) + "##" + std::to_string(i)).c_str()))
                {
                    c.selection.entity = CreateMeshEntity(c.scene, c.meshes.Name(i), false);
                    if (Nebula::Entity* e = c.scene.Find(c.selection.entity)) e->name = MeshDisplayName(c.meshes.Name(i));
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ModelLibrary::PathOf(c.meshes.Name(i)).c_str());
            }
            if (c.meshes.Count() == builtIn) ImGui::TextDisabled("Henüz model yok (OBJ, glTF, GLB).");
            ImGui::EndMenu();
        }
        if (c.objects)
        {
            // Nesne varlıkları (Nesne tarayıcısıyla aynı kütüphane); "Şekiller" yukarıda ayrı listelenir.
            ImGui::SeparatorText("Nesne varlıkları");
            for (const std::string& category : c.objects->Categories())
            {
                if (category == "Şekiller") continue;
                if (!ImGui::BeginMenu(category.c_str())) continue;
                for (const Nebula::ObjectAsset& asset : c.objects->All())
                {
                    if (asset.category != category) continue;
                    if (ImGui::MenuItem((asset.name + "##" + asset.id).c_str())) InstantiateObject(c, asset);
                    if (!asset.description.empty() && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", asset.description.c_str());
                }
                ImGui::EndMenu();
            }
        }
        if (c.scriptClasses && !c.scriptClasses->empty() && ImGui::BeginMenu(WithIcon(Icon::Code, "Betikli nesne").c_str()))
        {
            for (const std::string& name : *c.scriptClasses)
                if (ImGui::MenuItem(name.c_str()))
                {
                    c.selection.entity = CreateMeshEntity(c.scene, "Cube", false);
                    if (Nebula::Entity* e = c.scene.Find(c.selection.entity))
                    {
                        e->name = name;
                        e->transform.scale = { 0.4f, 0.4f, 0.4f };
                        e->script = Nebula::ScriptComponent{ name, true };
                    }
                }
            ImGui::EndMenu();
        }
    }

    void DrawHierarchyWindow(bool* open, EditorContext& c, const char* simulationName)
    {
        if (!ImGui::Begin("Hiyerarşi", open))
        {
            ImGui::End();
            return;
        }
        if (simulationName)
        {
            ImGui::TextWrapped("Etkin sahne: %s", simulationName);
            ImGui::TextDisabled("GPU simülasyonu: parametreler Simülasyon,");
            ImGui::TextDisabled("görünüm Efekt ayarları penceresinde.");
            ImGui::TextDisabled("Düzenleyici sahnesi: Sahne menüsü.");
            ImGui::End();
            return;
        }

        Nebula::Scene& scene = c.scene;
        ImGui::TextUnformatted(scene.name.c_str());
        ImGui::SameLine();
        ImGui::TextDisabled("(%zu nesne)", scene.Entities().size());

        if (ImGui::Button("+ Oluştur")) ImGui::OpenPopup("##create");
        if (ImGui::BeginPopup("##create"))
        {
            DrawCreateEntityMenuItems(c);
            ImGui::EndPopup();
        }
        const bool hasSelection = scene.Find(c.selection.entity) != nullptr;
        ImGui::SameLine();
        ImGui::BeginDisabled(!hasSelection);
        Nebula::EntityId duplicate = Nebula::InvalidEntity, destroy = Nebula::InvalidEntity;
        if (ImGui::Button("Çoğalt")) duplicate = c.selection.entity;
        ImGui::SameLine();
        if (ImGui::Button("Sil")) destroy = c.selection.entity;
        ImGui::EndDisabled();
        ImGui::Separator();

        ImGui::BeginChild("##entities");
        for (const Nebula::Entity& e : scene.Entities())
        {
            ImGui::PushID(static_cast<int>(e.id));
            std::string label = e.name;
            if (ModelLibrary::IsModelMesh(e.meshRenderer ? e.meshRenderer->mesh : std::string()) && g_iconFontLoaded) label = std::string(Icon::Model) + " " + label;
            if (e.rigidBody) label += "  [fizik]";
            if (e.script) label += "  [" + (e.script->className.empty() ? std::string("betik") : e.script->className) + "]";
            if (!e.active) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            if (ImGui::Selectable(label.c_str(), c.selection.entity == e.id, ImGuiSelectableFlags_AllowDoubleClick))
            {
                c.selection.entity = e.id;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && c.focusEntity) c.focusEntity(e.id);
            }
            if (!e.active) ImGui::PopStyleColor();
            if (ImGui::BeginPopupContextItem())
            {
                c.selection.entity = e.id;
                if (ImGui::MenuItem("Odaklan") && c.focusEntity) c.focusEntity(e.id);
                if (ImGui::MenuItem("Çoğalt", "Ctrl+D")) duplicate = e.id;
                if (ImGui::MenuItem("Sil", "Delete")) destroy = e.id;
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }
        // Boş alana tıklama seçimi kaldırır.
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered())
            c.selection.entity = Nebula::InvalidEntity;
        ImGui::EndChild();

        // Liste dolaşılırken vektör değiştirilmez: işlemler döngüden sonra uygulanır.
        if (duplicate != Nebula::InvalidEntity) c.selection.entity = scene.Duplicate(duplicate);
        if (destroy != Nebula::InvalidEntity)
        {
            scene.Destroy(destroy);
            if (c.selection.entity == destroy) c.selection.entity = Nebula::InvalidEntity;
        }
        ImGui::End();
    }

    void DrawInspectorWindow(bool* open, EditorContext& c, const char* simulationName)
    {
        if (!ImGui::Begin("Özellikler", open))
        {
            ImGui::End();
            return;
        }
        if (simulationName)
        {
            ImGui::TextDisabled("Simülasyon sahnesinde düzenlenebilir nesne yok.");
            ImGui::End();
            return;
        }
        Nebula::Entity* e = c.scene.Find(c.selection.entity);
        if (!e)
        {
            ImGui::TextDisabled("Hiyerarşiden bir nesne seçin.");
            ImGui::End();
            return;
        }

        ImGui::Checkbox("##active", &e->active);
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Etkin: kapalıysa çizilmez ve sistemler (fizik, animasyon) atlar.");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-ImGui::CalcTextSize("ID 0000").x - ImGui::GetStyle().ItemSpacing.x);
        InputString("##name", e->name);
        ImGui::SameLine();
        ImGui::TextDisabled("ID %u", e->id);

        DrawTransform(e->transform);
        if (e->meshRenderer) DrawMeshRenderer(c, *e);
        if (e->physicsMaterial) DrawPhysicsMaterial(c, *e);
        if (e->rigidBody) DrawRigidBody(c, c.scene, *e);
        if (e->collider) DrawCollider(c, c.scene, *e);
        if (e->rotator) DrawRotator(*e);
        if (e->trail) DrawTrail(*e);
        if (e->orbitLine) DrawOrbitLine(*e);
        if (e->atmosphere) DrawAtmosphere(c, *e);
        if (e->cockpit) DrawCockpit(*e);
        if (e->cabin) DrawCabin(*e);
        if (e->thruster) DrawThruster(*e);
        if (e->marker) DrawMarker(*e);
        if (e->playerController) DrawPlayerController(*e);
        if (e->pickup) DrawPickup(*e);
        if (e->trigger) DrawTrigger(*e);
        if (e->script) DrawScript(c, *e);
        if (e->rockField) DrawRockField(*e);
        if (e->light) DrawLight(*e);

        ImGui::Separator();
        if (ImGui::Button("Bileşen ekle", ImVec2(-1.0f, 0.0f))) ImGui::OpenPopup("##addcomponent");
        if (ImGui::BeginPopup("##addcomponent"))
        {
            if (ImGui::MenuItem("Mesh Renderer", nullptr, false, !e->meshRenderer)) e->meshRenderer = Nebula::MeshRendererComponent{};
            if (ImGui::MenuItem("Rijit cisim (fizik)", nullptr, false, !e->rigidBody)) e->rigidBody = Nebula::RigidBodyComponent{};
            if (ImGui::MenuItem("Çarpıştırıcı", nullptr, false, !e->collider)) e->collider = Nebula::ColliderComponent{};
            if (ImGui::MenuItem("Fiziksel malzeme", nullptr, false, !e->physicsMaterial)) e->physicsMaterial = Nebula::PhysicsMaterialComponent{};
            if (ImGui::MenuItem("Döndürücü (animasyon)", nullptr, false, !e->rotator)) e->rotator = Nebula::RotatorComponent{};
            if (ImGui::MenuItem("İz (yörünge çizgisi)", nullptr, false, !e->trail)) e->trail = Nebula::TrailComponent{};
            if (ImGui::MenuItem("Yörünge çizgisi", nullptr, false, !e->orbitLine)) e->orbitLine = Nebula::OrbitLineComponent{};
            if (ImGui::MenuItem("Atmosfer", nullptr, false, !e->atmosphere)) e->atmosphere = Nebula::AtmosphereComponent{};
            if (ImGui::MenuItem("Kokpit (araç içi görünüm)", nullptr, false, !e->cockpit)) e->cockpit = Nebula::CockpitComponent{};
            if (ImGui::MenuItem("Kabin (içinde gezilir)", nullptr, false, e->cockpit && !e->cabin)) e->cabin = Nebula::CabinComponent{};
            if (ImGui::MenuItem("İtici alevi", nullptr, false, !e->thruster)) e->thruster = Nebula::ThrusterComponent{};
            if (ImGui::MenuItem("Nokta ışık", nullptr, false, !e->light)) e->light = Nebula::LightComponent{};
            if (ImGui::MenuItem("HUD işareti (▼)", nullptr, false, !e->marker)) e->marker = Nebula::MarkerComponent{};
            ImGui::SeparatorText("Oyun mantığı");
            if (ImGui::MenuItem("Oyuncu kontrolü", nullptr, false, !e->playerController)) e->playerController = Nebula::PlayerControllerComponent{};
            if (ImGui::MenuItem("Toplanabilir", nullptr, false, !e->pickup)) e->pickup = Nebula::PickupComponent{};
            if (ImGui::MenuItem("Tetik bölgesi", nullptr, false, !e->trigger)) e->trigger = Nebula::TriggerComponent{};
            if (ImGui::MenuItem(WithIcon(Icon::Code, "Betik (C++)").c_str(), nullptr, false, !e->script))
            {
                e->script = Nebula::ScriptComponent{};
                if (c.scriptClasses && !c.scriptClasses->empty()) e->script->className = c.scriptClasses->front();
            }
            ImGui::EndPopup();
        }
        if (ImGui::Button("Odaklan", ImVec2(-1.0f, 0.0f)) && c.focusEntity) c.focusEntity(e->id);
        ImGui::End();
    }

    void DrawSceneSettingsWindow(bool* open, Nebula::Scene& scene, OrbitCamera& camera, bool editorScene,
        const std::function<void()>& focusSelection)
    {
        if (!ImGui::Begin("Sahne ayarları", open))
        {
            ImGui::End();
            return;
        }
        Nebula::SceneEnvironment& env = scene.environment;
        // Etiketler sağda: en uzun etiketin yeri ayrılır, dar panelde de kesilmez.
        ImGui::PushItemWidth(-ImGui::GetFontSize() * 8.5f);
        if (editorScene) InputString("Sahne adı", scene.name);

        ImGui::SeparatorText("Ortam");
        ImGui::ColorEdit3("Arka plan", env.background);
        if (editorScene)
        {
            ImGui::Checkbox("Zemin ızgarası (G)", &env.showGrid);
            ImGui::SameLine();
            ImGui::Checkbox("Seçim eksenleri", &env.showSelectionAxes);
            ImGui::SliderFloat("Izgara yüksekliği", &env.gridHeight, -20.0f, 20.0f, "%.2f m");
            ImGui::Checkbox("Izgara kamera hedefini izlesin", &env.gridFollowsCamera);
            HelpMarker("Izgara kamera hedefinin altına, çizgi aralığının katlarıyla taşınır: çizgiler dünyaya sabit kalır,\n"
                "ızgara sonsuz bir zemin gibi görünür.");

            ImGui::SeparatorText("Aydınlatma (Gerçekçi görünüm)");
            ImGui::SliderFloat("Güneş azimutu", &env.sunAzimuthDeg, -180.0f, 180.0f, "%.0f°");
            ImGui::SliderFloat("Güneş yüksekliği", &env.sunElevationDeg, -10.0f, 90.0f, "%.0f°");
            ImGui::ColorEdit3("Güneş rengi", env.sunColor, ImGuiColorEditFlags_NoInputs);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
            ImGui::DragFloat("Şiddet##sun", &env.sunIntensity, 0.05f, 0.0f, 50.0f, "%.2f");
            ImGui::Checkbox("Gölgeler", &env.shadows);
            if (env.shadows)
            {
                static const int sizes[] = { 512, 1024, 2048, 4096 };
                ImGui::SameLine();
                ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.45f);
                if (ImGui::BeginCombo("Harita", (std::to_string(env.shadowMapSize) + " px").c_str()))
                {
                    for (int s : sizes)
                        if (ImGui::Selectable((std::to_string(s) + " px").c_str(), env.shadowMapSize == s)) env.shadowMapSize = s;
                    ImGui::EndCombo();
                }
                ImGui::SliderFloat("Gölge mesafesi", &env.shadowDistance, 2.0f, 500.0f, "%.0f m", ImGuiSliderFlags_Logarithmic);
                HelpMarker("Gölge haritası (Williams 1978) + 3×3 yüzde-yakın süzgeç (PCF). Sahne bu yarıçaptan büyükse gölge\n"
                    "kutusu kamera hedefi çevresinde bu yarıçapla sınırlanır: küçük değer daha keskin gölge verir.");
            }
            ImGui::ColorEdit3("Gök rengi", env.skyColor, ImGuiColorEditFlags_NoInputs);
            ImGui::SameLine();
            ImGui::ColorEdit3("Zemin rengi", env.groundColor, ImGuiColorEditFlags_NoInputs);
            ImGui::SliderFloat("Ortam ışığı", &env.ambientIntensity, 0.0f, 3.0f, "%.2f");
            HelpMarker("YAKLAŞIK YÖNTEM: dolaylı ışık, gök ve zemin renkleri arasında yarıküre ortam ışığıyla verilir\n"
                "(Real-Time Rendering 4. bs. §10.3); ortam yansıması için Karis 2014 analitik çevre BRDF'si.\n"
                "Gerçek çevre haritası (IBL) ve küresel aydınlatma yoktur.");
            ImGui::SliderFloat("Sis yoğunluğu", &env.fogDensity, 0.0f, 0.5f, "%.3f /m", ImGuiSliderFlags_Logarithmic);
            if (env.fogDensity > 0.0f) { ImGui::SameLine(); ImGui::ColorEdit3("##fog", env.fogColor, ImGuiColorEditFlags_NoInputs); }
            HelpMarker("Üstel sis: görünürlük = e^(−ρ d) (Real-Time Rendering 4. bs. §14.4).");
            ImGui::DragFloat("Güneş aydınlığı (lx)", &env.sunIlluminanceLux, 500.0f, 0.0f, 200000.0f, env.sunIlluminanceLux > 0.0f ? "%.0f lx" : "varsayılan");
            HelpMarker("Güneş şiddetinin fiziksel karşılığı (güneşe dik yüzeyde aydınlık). Kamera ve göz algılayıcıları\n"
                "sahne ışıklılığını bununla cd/m²'ye çevirir. Atmosfer dışı: 133 800 lx (Darula, Kittler & Gueymard 2005).\n"
                "0: 100 000 lx varsayılır.");
            ImGui::Checkbox("Otomatik pozlama", &env.autoExposure);
            HelpMarker("Göz uyumu: sahnenin ışıklılık histogramının log-ortalamasından (boşluk ve ışıksız yer dışarıda)\n"
                "pozlama E = anahtar / L̄ (Reinhard 2002), üstel uyumla (Krawczyk 2005). Işık veren çizimler E ile\n"
                "çarpılır (ön pozlama, Frostbite 2014); çizgi ve işaretler etkilenmez. Gece şehir ışıkları için gerekir.");
            if (env.autoExposure)
            {
                ImGui::SliderFloat("Anahtar (orta gri)", &env.exposureKey, 0.02f, 1.0f, "%.3f", ImGuiSliderFlags_Logarithmic);
                ImGui::SliderFloat("Pozlama dengelemesi", &env.exposureCompensationEV, -3.0f, 3.0f, "%+.1f EV");
                HelpMarker("Ölçülen pozlamaya eklenen EV (fotoğraf makinesindeki ±EV düğmesi). Oyuncunun pozlama ayarıyla çarpılır.");
                ImGui::Checkbox("Merkez ağırlıklı ölçüm", &env.exposureCenterWeighted);
                HelpMarker("Histogramda her pikselin ağırlığı exp(−r²/2σ²), r ekran merkezine uzaklık (Unity HDRP 'Center\n"
                    "Weighted'). Uzayda sönük gök arka planı ölçümü ele geçirmez; merkezdeki araç doğru pozlanır.");
                if (env.exposureCenterWeighted) ImGui::SliderFloat("σ (kısa kenara göre)", &env.exposureCenterSigma, 0.05f, 1.0f, "%.2f");
                ImGui::SliderFloat("Yüzdelik alt", &env.exposureLowPercent, 0.0f, 0.99f, "%.2f");
                ImGui::SliderFloat("Yüzdelik üst", &env.exposureHighPercent, 0.01f, 1.0f, "%.3f");
                HelpMarker("Histogramın yalnız bu yüzdelik penceresi ölçülür (UE4 histogram pozlaması: 0,80–0,983).");
            }
            ImGui::Checkbox("Yıldızlı gök", &env.stars);
            HelpMarker("Yale Parlak Yıldız Kataloğu (9096 yıldız, J2000). Parlaklık 10^(−0,4 m), Güneş'e (V = −26,74) göre\n"
                "kalibre; renk B−V → sıcaklık → Planck × CIE 1931. Konum: dönme kutbu + enlem + yerel açı ile ufuk sistemine.\n"
                "Atmosfer saçılması yoktur: yalnız havasız gökler (Ay, uzay) için doğrudur.");
            if (env.stars)
            {
                ImGui::SliderFloat("Yıldız pozlaması", &env.starExposureEV, 0.0f, 20.0f, "+%.1f EV");
                HelpMarker("0 EV: yıldızlar Güneş ile aynı fiziksel ölçekte (Güneş aydınlığında sönük yıldızlar görünmez,\n"
                    "Apollo fotoğraflarındaki gibi). Pozitif değer yalnız yıldızlara ek pozlama uygular: uzun pozlamalı\n"
                    "ayrı bir gök çekimi gibi; göreli parlaklıklar ve renkler fiziksel kalır.");
                float pole[2] = { env.starPoleRaDeg, env.starPoleDecDeg };
                if (ImGui::DragFloat2("Dönme kutbu (α, δ)", pole, 0.1f, -360.0f, 360.0f, "%.4f°"))
                {
                    env.starPoleRaDeg = pole[0];
                    env.starPoleDecDeg = std::clamp(pole[1], -90.0f, 90.0f);
                }
                HelpMarker("Gök cisminin kuzey dönme kutbu, J2000 ekvator koordinatları (IAU WGCCRE).\n"
                    "Dünya: 0 / 90. Ay: 269,9949 / 66,5392. Mars: 317,681 / 52,887.");
                if (ImGui::SmallButton("Dünya")) { env.starPoleRaDeg = 0.0f; env.starPoleDecDeg = 90.0f; }
                ImGui::SameLine();
                if (ImGui::SmallButton("Ay")) { env.starPoleRaDeg = 269.9949f; env.starPoleDecDeg = 66.5392f; }
                ImGui::SliderFloat("Enlem", &env.starLatitudeDeg, -90.0f, 90.0f, "%.1f°");
                ImGui::SliderFloat("Yerel dönme açısı", &env.starLocalAngleDeg, 0.0f, 360.0f, "%.1f°");
                HelpMarker("Yerel meridyenin kutup düğümünden açısı (Dünya'da yerel yıldız zamanı × 15°/saat).");
            }

            ImGui::SeparatorText("Simülasyon modu");
            for (int i = 0; i < static_cast<int>(Nebula::SimulationMode::Count); ++i)
            {
                const auto mode = static_cast<Nebula::SimulationMode>(i);
                if (i > 0) ImGui::SameLine();
                if (ImGui::RadioButton(mode == Nebula::SimulationMode::Physics ? "Fizik" : "Oyun", env.mode == mode)) env.mode = mode;
            }
            HelpMarker("Fizik modu: yalnızca fizik yasaları. Hız-Verlet, çarpışma anı adım içinde kesin bulunur (olay güdümlü),\n"
                "Newton çarpma yasası, kalıcı temasta Signorini koşulu; kayıp enerji hesapta tutulur.\n\n"
                "Oyun modu (yaklaşık yöntem): oyun motorlarındaki gibi yarı örtük Euler, ayrık çarpışma tespiti,\n"
                "ardışık dürtüler, Baumgarte konum düzeltmesi ve sürtünme (Catto 2006). Hızlıdır, kararlıdır;\n"
                "enerji korunmaz, küçük iç içe geçmeler olur.");
            if (env.mode == Nebula::SimulationMode::Physics)
            {
                const double zero = 0.0, one = 1.0;
                ImGui::SliderScalar("Çarpma katsayısı e", ImGuiDataType_Double, &env.restitution, &zero, &one, "%.3f");
                HelpMarker("Newton'un çarpma yasası: çarpışma sonrası bağıl normal hız = -e × önceki.\n"
                    "e = 1 tam esnek (kinetik enerji korunur), e = 0 tam esnek olmayan (cisimler birlikte kalır).\n"
                    "e bir malzeme çiftinin özelliğidir; sahnedeki tüm çiftler için geçerlidir.");
            }
            else
            {
                ImGui::SliderInt("Çözücü yinelemesi", &env.solverIterations, 1, 50);
                const double bMin = 0.0, bMax = 1.0, sMin = 0.0, sMax = 0.05, tMin = 0.0, tMax = 5.0;
                ImGui::SliderScalar("Baumgarte β", ImGuiDataType_Double, &env.baumgarte, &bMin, &bMax, "%.2f");
                ImGui::SliderScalar("İç içe geçme payı", ImGuiDataType_Double, &env.penetrationSlop, &sMin, &sMax, "%.4f m");
                ImGui::SliderScalar("Sekme eşiği", ImGuiDataType_Double, &env.restitutionThreshold, &tMin, &tMax, "%.2f m/s");
                HelpMarker("Yaklaşık yöntem parametreleri (Catto 2006; Box2D varsayılanları: 0,2 / 0,005 m / 1 m/s).");
            }

            ImGui::SeparatorText("Fizik (dünya)");
            ImGui::DragScalarN("Yerçekimi (m/s²)", ImGuiDataType_Double, env.gravity, 3, 0.01f, nullptr, nullptr, "%.5f");
            if (ImGui::SmallButton("Dünya")) { env.gravity[0] = 0.0; env.gravity[1] = -9.80665; env.gravity[2] = 0.0; }
            ImGui::SameLine();
            if (ImGui::SmallButton("Ay")) { env.gravity[0] = 0.0; env.gravity[1] = -1.62; env.gravity[2] = 0.0; }
            ImGui::SameLine();
            if (ImGui::SmallButton("Mars")) { env.gravity[0] = 0.0; env.gravity[1] = -3.71; env.gravity[2] = 0.0; }
            ImGui::SameLine();
            if (ImGui::SmallButton("Yok (uzay)")) env.gravity[0] = env.gravity[1] = env.gravity[2] = 0.0;
            HelpMarker("Yüzeye yakın düzgün yerçekimi alanı. Dünya: standart g_n = 9,80665 m/s² (3. CGPM, 1901).\n"
                "Ay 1,62 ve Mars 3,71 m/s²: NASA gezegen bilgi sayfaları (Moon / Mars Fact Sheet).");
            ImGui::Checkbox("Cisimler arası kütleçekimi", &env.mutualGravity);
            ImGui::BeginDisabled(!env.celestialFrame);
            InputString("Efemeris dosyası", env.ephemeris);
            ImGui::EndDisabled();
            HelpMarker("Gök cisimlerinin konumu. Boş: düşük duyarlıklı formüller (Ay yaklaşık 0,3 derece).\n"
                "Assets/Ephemerides/de440_1968_2040.neph: JPL DE440 kesiti (Ay 1 km'den iyi). Değiştirmek, formüllerle\n"
                "hesaplanmış uçuş planlarını geçersiz kılar.");
            ImGui::BeginDisabled(!env.mutualGravity || !env.celestialFrame);
            ImGui::Checkbox("Dünya'nın basıklığı (J2)", &env.oblateness);
            ImGui::EndDisabled();
            HelpMarker("İkinci bölgesel harmonik J2 = 1,0826359e-3 (IERS 2010). Alçak yörüngenin düğümünü kaydırır: ISS'de günde\n"
                "yaklaşık -5 derece. Gök çerçevesi gerektirir; açıkken ISS gibi yörüngedeki cisimler de aynı alanda yayılır.");
            {
                int backend = static_cast<int>(env.gravityBackend);
                const char* names[] = { Nebula::ComputeBackendDisplayName(Nebula::ComputeBackend::Cpu),
                    Nebula::ComputeBackendDisplayName(Nebula::ComputeBackend::Gpu) };
                if (ImGui::Combo("Kütleçekim hesabı", &backend, names, 2)) env.gravityBackend = static_cast<Nebula::ComputeBackend>(backend);
                HelpMarker("Cisimler arası çekim ivmesinin hesaplandığı yer. İki yol aynı formülü aynı toplama sırasıyla uygular\n"
                    "(doğrudan toplama, Aarseth 2003 §1.2); sonuçlar birkaç ulp içinde aynıdır.\n"
                    "GPU: çift duyarlıklı compute shader. Cihaz fp64 desteklemiyorsa CPU kullanılır (Fizik panelinde görünür).\n"
                    "Az cisimde GPU'ya gönderme/geri okuma maliyeti hesaptan büyüktür; GPU yolu çok cisim ve toplu rota içindir.");
            }
            ImGui::TextDisabled("G = 6,67430e-11 m³ kg⁻¹ s⁻² (CODATA 2018)");
            InputString("Referans cismi (serbest düşen)", env.gravityFrame);
            HelpMarker("Boş: eylemsiz çerçeve. Bir nesne adı (ör. \"Ay\"): sahne o kinematik cisme bağlı, çerçeve diğer cisimlerin\n"
                "çekimiyle serbest düşer; dinamik cisimlere yalnız gelgit (üçüncü cisim) ivmesi kalır:\n"
                "a = Σ GMⱼ [(xⱼ − x)/|xⱼ − x|³ − (xⱼ − x_ref)/|xⱼ − x_ref|³]  (Curtis §10.10).");

            ImGui::Checkbox("Gök çerçevesi (cisme bağlı, dönen)", &env.celestialFrame);
            HelpMarker("Sahne, referans cisminin yüzeyindeki noktaya bağlı yerel ufuk çerçevesidir ve cisimle birlikte döner.\n"
                "Gök cisimleri (Gök cismi bileşeni), Güneş yönü ve yıldızlar her karede tarihten konur (JPL efemerisi, IAU dönme\n"
                "modeli); dinamik cisimlere Coriolis −2ω×v, merkezkaç −ω×(ω×r) ve −ω̇×r eklenir (Goldstein §4.10).");
            if (env.celestialFrame)
            {
                ImGui::InputDouble("Başlangıç (Jülyen günü)", &env.epochJd, 1.0, 10.0, "%.5f");
                ImGui::InputDouble("Enlem (°)", &env.siteLatitudeDeg, 0.1, 1.0, "%.4f");
                ImGui::InputDouble("Boylam (°, doğu +)", &env.siteLongitudeDeg, 0.1, 1.0, "%.4f");
                ImGui::TextDisabled("|ω| = %.4e rad/s", std::sqrt(env.frameOmega[0] * env.frameOmega[0] + env.frameOmega[1] * env.frameOmega[1] +
                    env.frameOmega[2] * env.frameOmega[2]));
            }

            ImGui::SeparatorText("Zaman");
            int hz = static_cast<int>(std::lround(1.0 / std::max(env.fixedTimeStep, 1e-6)));
            if (ImGui::SliderInt("Fizik frekansı", &hz, 30, 4000, "%d Hz", ImGuiSliderFlags_Logarithmic))
                env.fixedTimeStep = 1.0 / std::max(hz, 1);
            HelpMarker("Sabit fizik adımı h = 1 / frekans. Kare hızından bağımsızdır (Fiedler 2004, \"Fix Your Timestep!\").\n"
                "Hız-Verlet'in hatası h² ile küçülür: frekansı iki katına çıkarmak enerji hatasını yaklaşık dörde böler.");
            const double minScale = 0.01, maxScale = 100.0;
            ImGui::SliderScalar("Zaman ölçeği", ImGuiDataType_Double, &env.timeScale, &minScale, &maxScale, "%.3f ×", ImGuiSliderFlags_Logarithmic);
            ImGui::SliderInt("Kare başına en fazla adım", &env.maxSubSteps, 1, 512);
            HelpMarker("Gereken adım sayısı bunu aşarsa simülasyon gerçek zamandan yavaş oynar (sonuç değişmez).");
        }

        ImGui::SeparatorText("Kamera");
        ImGui::Checkbox("Ortografik (P)", &camera.orthographic);
        ImGui::SliderFloat("Görüş açısı (FOV)", &camera.fovDeg, 10.0f, 120.0f, "%.0f°");
        ImGui::SliderFloat("Mesafe", &camera.distance, OrbitCamera::MinDistance, OrbitCamera::MaxDistance, "%.2f", ImGuiSliderFlags_Logarithmic);
        ImGui::SliderFloat("Yatay açı", &camera.yawDeg, -180.0f, 180.0f, "%.0f°");
        ImGui::SliderFloat("Dikey açı", &camera.pitchDeg, -89.0f, 89.0f, "%.0f°");
        ImGui::DragScalarN("Hedef", ImGuiDataType_Double, &camera.target.x, 3, 0.01f, nullptr, nullptr, "%.3f");
        if (editorScene && focusSelection && ImGui::Button("Seçili nesneye odaklan")) focusSelection();
        ImGui::PopItemWidth();
        ImGui::End();
    }

    PlayAction DrawPhysicsControls(const Nebula::Scene& scene, const Nebula::PhysicsWorld& physics, bool playing, bool inPlayMode)
    {
        PlayAction action = PlayAction::None;
        const Nebula::PhysicsDiagnostics& d = physics.GetDiagnostics();
        const Nebula::SceneEnvironment& env = scene.environment;

        if (ImGui::CollapsingHeader("Rijit cisim fiziği", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (ImGui::Button(playing ? "Duraklat (Boşluk)" : "Oynat (Boşluk)")) action = playing ? PlayAction::Pause : PlayAction::Play;
            ImGui::SameLine();
            ImGui::BeginDisabled(playing);
            if (ImGui::Button("Bir adım")) action = PlayAction::StepOnce;
            ImGui::EndDisabled();
            // Dar panelde kesilmek yerine alt satıra iner.
            const float stopWidth = ImGui::CalcTextSize("Durdur (başa dön)").x + 2.0f * ImGui::GetStyle().FramePadding.x;
            ImGui::SameLine();
            if (ImGui::GetContentRegionAvail().x < stopWidth) ImGui::NewLine();
            ImGui::BeginDisabled(!inPlayMode);
            if (ImGui::Button("Durdur (başa dön)")) action = PlayAction::Stop;
            ImGui::EndDisabled();
            ImGui::TextDisabled("%s", !inPlayMode ? "Düzenleme modu" : (playing ? "Oynatılıyor" : "Duraklatıldı"));
            HelpMarker("Oynat: sahnenin o anki hali saklanır ve fizik çalışır. Durdur: saklanan hal geri yüklenir\n"
                "(oyun motorlarındaki Play/Stop davranışı). Oynatırken yapılan değişiklikler durdurunca kaybolur.");

            ImGui::Text("t = %.3f s   adım: %llu   cisim: %d", d.time, static_cast<unsigned long long>(d.steps), d.bodyCount);
            ImGui::TextDisabled("h = %.3g s (%.0f Hz)   zaman ölçeği × %.3g", env.fixedTimeStep, 1.0 / std::max(env.fixedTimeStep, 1e-9), env.timeScale);
            if (env.mutualGravity)
            {
                ImGui::TextDisabled("Kütleçekim hesabı: %s", Nebula::ComputeBackendDisplayName(d.gravityBackend));
                if (env.gravityBackend == Nebula::ComputeBackend::Gpu && !d.gpuGravityAvailable)
                    ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "GPU seçili ama cihaz fp64 compute desteklemiyor: CPU kullanılıyor");
            }
            if (d.fellBehind && playing)
                ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "Adım sınırı aşıldı: gerçek zamandan yavaş oynatılıyor");
            HelpMarker("Kuvvetler: düzgün yerçekimi alanı ve Newton'un evrensel çekim yasası (nokta kütleler, yumuşatma yok).\n"
                "İntegrasyon: hız-Verlet (Verlet 1967; Swope ve ark. 1982), simplektik: enerji hatası sınırlı kalır,\n"
                "zamanla sürüklenmez (Hairer, Lubich & Wanner 2003). Konumlar çift duyarlıkla (double) tutulur.\n"
                "Çarpışma: fizik modunda olay güdümlü kesin yöntem, oyun modunda ardışık dürtüler (yaklaşık).\n"
                "Dönme dinamiği henüz yok.");

            ImGui::SeparatorText(env.mode == Nebula::SimulationMode::Physics ? "Çarpışma (fizik modu)" : "Çarpışma (oyun modu — yaklaşık)");
            ImGui::Text("Çarpıştırıcı: %d   çarpışma: %llu", d.colliderCount, static_cast<unsigned long long>(d.collisions));
            if (env.mode == Nebula::SimulationMode::Physics)
            {
                ImGui::Text("Kalıcı temas: %d   mesafe hatası: %.2e m", d.restingContacts, d.maxContactDrift);
                if (d.overlappingPairs > 0)
                    ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "%d çift iç içe yerleştirilmiş: fiziksel değil, çarpışmaları atlanır", d.overlappingPairs);
                if (d.eventLimitHit)
                    ImGui::TextColored(ImVec4(1.0f, 0.5f, 0.4f, 1.0f), "Adımdaki olay sınırı aşıldı: adımın kalanı atlandı");
            }
            else
            {
                ImGui::Text("Temas: %d   en büyük iç içe geçme: %.4f m", d.gameContacts, d.maxPenetration);
            }

            ImGui::SeparatorText("Korunum ölçümü");
            if (d.energyValid)
            {
                const double E = d.kineticEnergy + d.potentialEnergy;
                const double dE = E - d.baselineEnergy;
                ImGui::Text("K = %.6g J   U = %.6g J", d.kineticEnergy, d.potentialEnergy);
                ImGui::Text("E = %.9g J", E);
                const bool gameMode = env.mode == Nebula::SimulationMode::Game;
                if (!gameMode && d.dissipatedEnergy > 0.0)
                    ImGui::Text("Çarpışmalarda dağılan: %.6g J", d.dissipatedEnergy);
                const double balance = dE + (gameMode ? 0.0 : d.dissipatedEnergy);
                if (std::fabs(d.baselineEnergy) > 0.0)
                    ImGui::Text("(ΔE + dağılan) / |E₀| = %.3e   (t₀ = %.3f s)", balance / std::fabs(d.baselineEnergy), d.baselineTime);
                else
                    ImGui::Text("ΔE + dağılan = %.3e J   (t₀ = %.3f s)", balance, d.baselineTime);
                if (gameMode)
                    ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "Oyun modu: enerji hesabı tutulmaz (yaklaşık yöntem)");
                else if (!d.energyConserved)
                    ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "Kinematik cisim dış iş yapıyor: enerji korunmaz");
                const double p = std::sqrt(d.momentum[0] * d.momentum[0] + d.momentum[1] * d.momentum[1] + d.momentum[2] * d.momentum[2]);
                ImGui::Text("Toplam momentum |P| = %.4g kg m/s", p);
                const bool externalField = env.gravity[0] != 0.0 || env.gravity[1] != 0.0 || env.gravity[2] != 0.0;
                if (externalField) ImGui::TextDisabled("Düzgün yerçekimi dış kuvvettir: momentum korunmaz.");
                HelpMarker("E = K + U. K = Σ ½ m v², U = -Σ m g·x - Σ G mᵢ mⱼ / rᵢⱼ.\n"
                    "Korunumlu sistemde E sabit olmalıdır; görülen küçük salınım integrasyon hatasıdır ve h² ile küçülür.\n"
                    "Nesne düzenlenince (konum, hız, kütle, bayrak) ölçüm yeni durumdan yeniden başlar.");
                if (ImGui::SmallButton("Ölçümü yeniden başlat")) action = PlayAction::RestartMeasurement;
            }
            else
            {
                ImGui::PushTextWrapPos(0.0f);
                ImGui::TextDisabled("Sahnede etkin rijit cisim yok (Oluştur > Fiziksel küre).");
                ImGui::PopTextWrapPos();
            }
        }
        return action;
    }
}

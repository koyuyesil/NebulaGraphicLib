#include "EditorPanels.h"

#include "ScenePresets.h"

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

    namespace
    {
        // std::string için ImGui metin kutusu (imgui_stdlib olmadan): sabit tamponla düzenler.
        bool InputString(const char* label, std::string& value)
        {
            char buffer[128];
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
            ImGui::DragFloat3("Konum (m)", &t.position.x, 0.01f);
            ImGui::DragFloat3("Dönüş (°)", &t.rotationDeg.x, 0.5f);
            ImGui::DragFloat3("Ölçek", &t.scale.x, 0.01f, 0.001f, 1000.0f);
            if (ImGui::Button("Transform'u sıfırla")) t = Nebula::TransformComponent{};
        }

        void DrawMeshRenderer(EditorContext& c, Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Mesh Renderer", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::MeshRendererComponent& mr = *e.meshRenderer;
                const int current = c.meshes.Find(mr.mesh);
                if (ImGui::BeginCombo("Mesh", current >= 0 ? mr.mesh.c_str() : "(bulunamadı)"))
                {
                    for (size_t i = 0; i < c.meshes.Count(); ++i)
                    {
                        const bool selected = static_cast<int>(i) == current;
                        if (ImGui::Selectable(c.meshes.Name(i).c_str(), selected)) mr.mesh = c.meshes.Name(i);
                        if (selected) ImGui::SetItemDefaultFocus();
                    }
                    ImGui::EndCombo();
                }
                ImGui::Checkbox("Görünür", &mr.visible);
                if (current >= 0)
                {
                    const PrimitiveEntry& info = c.meshes.Get(static_cast<size_t>(current), c.effects.featureEdges, c.effects.creaseAngle);
                    ImGui::TextDisabled("Köşe: %zu   Üçgen: %zu   Kenar: %zu", info.data.vertices.size(), info.data.triangles.size() / 3,
                        c.effects.featureEdges && !info.data.pointCloud ? info.featureLineCount : info.data.lines.size() / 2);
                    ImGui::TextDisabled("Sınır küresi yarıçapı: %.3f m", MeshRadius(c, e));
                }
                ImGui::TextDisabled("Malzeme ve görünüm modu: Efekt ayarları penceresi.");
            }
            if (!keep) e.meshRenderer.reset();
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

        void DrawRigidBody(const Nebula::Scene& scene, Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("Rijit cisim (fizik)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::RigidBodyComponent& rb = *e.rigidBody;
                double mass = rb.mass;
                if (ImGui::InputDouble("Kütle (kg)", &mass, 0.0, 0.0, "%.6g")) rb.mass = std::max(mass, 1e-30);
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

                const double v2 = rb.velocity[0] * rb.velocity[0] + rb.velocity[1] * rb.velocity[1] + rb.velocity[2] * rb.velocity[2];
                ImGui::TextDisabled("|v| = %.4g m/s   K = %.4g J   |p| = %.4g kg m/s", std::sqrt(v2), 0.5 * rb.mass * v2, rb.mass * std::sqrt(v2));
                if (ImGui::Button("Hızı sıfırla")) rb.velocity[0] = rb.velocity[1] = rb.velocity[2] = 0.0;
                ImGui::TextDisabled("Cisim nokta kütledir; çarpışma henüz modellenmez.");
            }
            if (!keep) e.rigidBody.reset();
        }

        void DrawTrail(Nebula::Entity& e)
        {
            bool keep = true;
            if (ImGui::CollapsingHeader("İz (yörünge çizgisi)", &keep, ImGuiTreeNodeFlags_DefaultOpen))
            {
                Nebula::TrailComponent& t = *e.trail;
                ImGui::SliderInt("Nokta sayısı", &t.maxPoints, 16, 8000);
                ImGui::SliderFloat("Nokta aralığı", &t.minSpacing, 0.001f, 1.0f, "%.3f m", ImGuiSliderFlags_Logarithmic);
                ImGui::ColorEdit4("Renk", t.color, ImGuiColorEditFlags_NoInputs);
                ImGui::SameLine();
                if (ImGui::Button("Temizle")) t.points.clear();
                ImGui::TextDisabled("%zu nokta", t.points.size());
            }
            if (!keep) e.trail.reset();
        }
    }

    void DrawCreateEntityMenuItems(EditorContext& c)
    {
        if (ImGui::MenuItem("Boş nesne"))
            c.selection.entity = c.scene.CreateEntity("Boş nesne").id;
        if (ImGui::BeginMenu("Mesh"))
        {
            for (size_t i = 0; i < c.meshes.Count(); ++i)
                if (ImGui::MenuItem(c.meshes.Name(i).c_str()))
                    c.selection.entity = CreateMeshEntity(c.scene, c.meshes.Name(i), false);
            ImGui::EndMenu();
        }
        if (ImGui::MenuItem("Fiziksel küre (rijit cisim + iz)"))
        {
            const Nebula::EntityId id = CreateMeshEntity(c.scene, "Ico Sphere", true);
            if (Nebula::Entity* e = c.scene.Find(id))
            {
                e->name = "Fiziksel küre";
                e->transform.scale = { 0.25f, 0.25f, 0.25f };
            }
            c.selection.entity = id;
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
            if (e.rigidBody) label += "  [fizik]";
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
        if (e->rigidBody) DrawRigidBody(c.scene, *e);
        if (e->rotator) DrawRotator(*e);
        if (e->trail) DrawTrail(*e);

        ImGui::Separator();
        if (ImGui::Button("Bileşen ekle", ImVec2(-1.0f, 0.0f))) ImGui::OpenPopup("##addcomponent");
        if (ImGui::BeginPopup("##addcomponent"))
        {
            if (ImGui::MenuItem("Mesh Renderer", nullptr, false, !e->meshRenderer)) e->meshRenderer = Nebula::MeshRendererComponent{};
            if (ImGui::MenuItem("Rijit cisim (fizik)", nullptr, false, !e->rigidBody)) e->rigidBody = Nebula::RigidBodyComponent{};
            if (ImGui::MenuItem("Döndürücü (animasyon)", nullptr, false, !e->rotator)) e->rotator = Nebula::RotatorComponent{};
            if (ImGui::MenuItem("İz (yörünge çizgisi)", nullptr, false, !e->trail)) e->trail = Nebula::TrailComponent{};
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
            ImGui::TextDisabled("G = 6,67430e-11 m³ kg⁻¹ s⁻² (CODATA 2018)");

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
        ImGui::DragFloat3("Hedef", &camera.target.x, 0.01f);
        if (editorScene && focusSelection && ImGui::Button("Seçili nesneye odaklan")) focusSelection();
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
            ImGui::SameLine();
            ImGui::BeginDisabled(!inPlayMode);
            if (ImGui::Button("Durdur (başa dön)")) action = PlayAction::Stop;
            ImGui::EndDisabled();
            ImGui::TextDisabled("%s", !inPlayMode ? "Düzenleme modu" : (playing ? "Oynatılıyor" : "Duraklatıldı"));
            HelpMarker("Oynat: sahnenin o anki hali saklanır ve fizik çalışır. Durdur: saklanan hal geri yüklenir\n"
                "(oyun motorlarındaki Play/Stop davranışı). Oynatırken yapılan değişiklikler durdurunca kaybolur.");

            ImGui::Text("t = %.3f s   adım: %llu   cisim: %d", d.time, static_cast<unsigned long long>(d.steps), d.bodyCount);
            ImGui::TextDisabled("h = %.3g s (%.0f Hz)   zaman ölçeği × %.3g", env.fixedTimeStep, 1.0 / std::max(env.fixedTimeStep, 1e-9), env.timeScale);
            if (d.fellBehind && playing)
                ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "Adım sınırı aşıldı: gerçek zamandan yavaş oynatılıyor");
            HelpMarker("Kuvvetler: düzgün yerçekimi alanı ve Newton'un evrensel çekim yasası (nokta kütleler, yumuşatma yok).\n"
                "İntegrasyon: hız-Verlet (Verlet 1967; Swope ve ark. 1982), simplektik: enerji hatası sınırlı kalır,\n"
                "zamanla sürüklenmez (Hairer, Lubich & Wanner 2003). Konumlar çift duyarlıkla (double) tutulur.\n"
                "Çarpışma ve dönme dinamiği henüz yok.");

            ImGui::SeparatorText("Korunum ölçümü");
            if (d.energyValid)
            {
                const double E = d.kineticEnergy + d.potentialEnergy;
                const double dE = E - d.baselineEnergy;
                ImGui::Text("K = %.6g J   U = %.6g J", d.kineticEnergy, d.potentialEnergy);
                ImGui::Text("E = %.9g J", E);
                if (std::fabs(d.baselineEnergy) > 0.0)
                    ImGui::Text("ΔE / |E₀| = %.3e   (t₀ = %.3f s)", dE / std::fabs(d.baselineEnergy), d.baselineTime);
                else
                    ImGui::Text("ΔE = %.3e J   (t₀ = %.3f s)", dE, d.baselineTime);
                if (!d.energyConserved)
                    ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f), "Kinematik çekim kaynağı var: enerji korunmaz");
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
                ImGui::TextDisabled("Sahnede etkin rijit cisim yok (Oluştur > Fiziksel küre).");
            }
        }
        return action;
    }
}

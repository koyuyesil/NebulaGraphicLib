#include "ObjectBrowserPanel.h"

#include "EditorCommands.h"
#include "../Runtime/Assets/ModelLibrary.h"
#include "EntityFactory.h"

#include "imgui.h"

#include <algorithm>
#include <cctype>
#include <filesystem>

namespace NebulaApp
{
    namespace
    {
        constexpr const char* ModelsCategory = "Modeller";

        // Büyük/küçük harf duyarsız arama (ASCII + Türkçe harfler kimlik katlamasıyla).
        bool Matches(const Nebula::ObjectAsset& a, const char* filter)
        {
            if (!filter[0]) return true;
            const std::string needle = Nebula::ObjectAssetLibrary::MakeId(filter);
            return Nebula::ObjectAssetLibrary::MakeId(a.name).find(needle) != std::string::npos ||
                Nebula::ObjectAssetLibrary::MakeId(a.category).find(needle) != std::string::npos;
        }

        const Nebula::PhysicalMaterialDatabase& Materials(const EditorContext& c)
        {
            return c.physicalMaterials ? *c.physicalMaterials : Nebula::PhysicalMaterialDatabase::BuiltIn();
        }

        void ComponentSummary(const Nebula::Entity& e)
        {
            std::string s;
            auto add = [&](const char* name) { if (!s.empty()) s += ", "; s += name; };
            if (e.meshRenderer) add(("Mesh: " + MeshDisplayName(e.meshRenderer->mesh)).c_str());
            if (e.physicsMaterial) add("Fiziksel malzeme");
            if (e.rigidBody) add("Rijit cisim");
            if (e.collider) add(e.collider->shape == Nebula::ColliderShape::Plane ? "Düzlem çarpıştırıcı" : "Küre çarpıştırıcı");
            if (e.light) add("Nokta ışık");
            if (e.rotator) add("Döndürücü");
            if (e.trail) add("İz");
            if (e.playerController) add("Oyuncu kontrolü");
            if (e.pickup) add("Toplanabilir");
            if (e.trigger) add("Tetik");
            if (e.script) add(("Betik: " + e.script->className).c_str());
            ImGui::TextWrapped("Bileşenler: %s", s.empty() ? "yok" : s.c_str());
        }

        // Fizik özelliklerinin önizlemesi: varlık sahneye eklenince alacağı değerler.
        void PhysicsSummary(const EditorContext& c, const Nebula::ObjectAsset& a)
        {
            const Nebula::Entity& e = a.prototype;
            if (!e.physicsMaterial)
            {
                if (e.rigidBody) ImGui::Text("Kütle: %.6g kg (elle)", e.rigidBody->mass);
                else ImGui::TextDisabled("Fiziksel malzeme yok.");
                if (e.collider) ImGui::Text("μ = %.2f   e = %.2f", e.collider->friction, e.collider->restitution);
                return;
            }
            const Nebula::PhysicalMaterial* m = Materials(c).Find(e.physicsMaterial->material);
            if (!m) { ImGui::TextDisabled("Bilinmeyen malzeme: %s", e.physicsMaterial->material.c_str()); return; }
            ImGui::Text("Malzeme: %s", m->name.c_str());
            ImGui::Text("ρ = %.0f kg/m³   μ = %.2f   e = %.2f", m->density, m->friction, m->restitution);
            const Nebula::PhysicalVolume v = Nebula::ComputePhysicalVolume(e, c.meshVolume);
            if (v.model != Nebula::VolumeModel::None)
            {
                ImGui::Text("V = %.6g m³ (%s)", v.volume, Nebula::VolumeModelName(v.model));
                if (e.rigidBody && e.physicsMaterial->massFromVolume) ImGui::Text("Kütle m = ρV = %.6g kg", m->density * v.volume);
                else if (e.rigidBody) ImGui::Text("Kütle: %.6g kg (elle)", e.rigidBody->mass);
                else ImGui::TextDisabled("Durağan (rijit cisim yok); ρV = %.6g kg", m->density * v.volume);
            }
            else ImGui::TextDisabled("Hacim tanımsız (açık mesh).");
            ImGui::TextDisabled("%s", m->source.c_str());
        }

        // İçe aktarılan model için bellekte varlık (dosyaya kaydedilmez).
        Nebula::ObjectAsset ModelAsset(const std::string& meshName)
        {
            Nebula::Entity e;
            e.name = MeshDisplayName(meshName);
            e.meshRenderer = Nebula::MeshRendererComponent{};
            e.meshRenderer->mesh = meshName;
            e.physicsMaterial = Nebula::PhysicsMaterialComponent{ "abs", true };
            Nebula::ObjectAsset a = Nebula::ObjectAssetLibrary::FromEntity(e, e.name, ModelsCategory,
                "İçe aktarılan model: " + ModelLibrary::PathOf(meshName));
            a.id = "model_" + Nebula::ObjectAssetLibrary::MakeId(ModelLibrary::PathOf(meshName));
            return a;
        }
    }

    void ObjectBrowserPanel::Draw(bool* open, EditorContext& c, const std::string& assetDirectory)
    {
        if (!ImGui::Begin("Nesne tarayıcı", open) || !c.objects)
        {
            ImGui::End();
            return;
        }
        Nebula::ObjectAssetLibrary& lib = *c.objects;

        // Görünen varlıklar: kütüphane + içe aktarılan modeller.
        std::vector<Nebula::ObjectAsset> models;
        for (size_t i = c.meshes.BuiltInCount(); i < c.meshes.Count(); ++i) models.push_back(ModelAsset(c.meshes.Name(i)));
        std::vector<std::string> categories = lib.Categories();
        if (!models.empty()) categories.push_back(ModelsCategory);
        if (m_category.empty() || std::find(categories.begin(), categories.end(), m_category) == categories.end())
            m_category = categories.empty() ? std::string() : categories.front();

        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##filter", "Ara (ad veya kategori)", m_filter, sizeof(m_filter));

        const float listWidth = ImGui::GetContentRegionAvail().x * 0.55f;
        // Genişlik her karede orandan: ResizeX ilk karenin (yerleşim oturmadan) genişliğini saklayıp ayrıntıları sıkıştırıyordu.
        ImGui::BeginChild("##assets", ImVec2(listWidth, 0), ImGuiChildFlags_Borders);
        const Nebula::ObjectAsset* selected = nullptr;
        auto listAsset = [&](const Nebula::ObjectAsset& a) {
            if (!Matches(a, m_filter)) return;
            if (a.id == m_selected) selected = &a;
            if (ImGui::Selectable((a.name + "##" + a.id).c_str(), a.id == m_selected, ImGuiSelectableFlags_AllowDoubleClick))
            {
                m_selected = a.id;
                selected = &a;
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) InstantiateObject(c, a);
            }
            if (ImGui::BeginDragDropSource())
            {
                ImGui::SetDragDropPayload("NEBULA_OBJECT_ASSET", a.id.c_str(), a.id.size() + 1);
                ImGui::Text("%s", a.name.c_str());
                ImGui::EndDragDropSource();
            }
        };
        const bool searching = m_filter[0] != 0;
        for (const std::string& category : categories)
        {
            // Arama yapılırken tüm kategoriler açık listelenir.
            ImGui::SetNextItemOpen(searching || category == m_category, searching ? ImGuiCond_Always : ImGuiCond_Appearing);
            if (!ImGui::TreeNodeEx(category.c_str(), ImGuiTreeNodeFlags_SpanAvailWidth)) continue;
            if (ImGui::IsItemToggledOpen()) m_category = category;
            if (category == ModelsCategory)
                for (const Nebula::ObjectAsset& a : models) listAsset(a);
            else
                for (const Nebula::ObjectAsset& a : lib.All())
                    if (a.category == category) listAsset(a);
            ImGui::TreePop();
        }
        ImGui::EndChild();
        if (!selected && !m_selected.empty())
        {
            selected = lib.Find(m_selected);
            for (const Nebula::ObjectAsset& a : models)
                if (!selected && a.id == m_selected) selected = &a;
        }

        ImGui::SameLine();
        ImGui::BeginChild("##details", ImVec2(0, 0));
        if (selected)
        {
            ImGui::SeparatorText(selected->name.c_str());
            if (!selected->description.empty()) ImGui::TextWrapped("%s", selected->description.c_str());
            ComponentSummary(selected->prototype);
            ImGui::Spacing();
            PhysicsSummary(c, *selected);
            ImGui::Spacing();
            if (ImGui::Button(WithIcon(Icon::Add, "Sahneye ekle").c_str(), ImVec2(-FLT_MIN, 0))) InstantiateObject(c, *selected);
            if (!selected->path.empty())
            {
                ImGui::TextDisabled("Dosya: %s", selected->path.c_str());
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Varlık dosyası metindir; değiştirip \"Yeniden yükle\" ile okuyabilirsiniz.");
            }
        }
        else
        {
            ImGui::TextDisabled("Bir varlık seçin. Çift tık: sahneye ekler.");
        }

        ImGui::SeparatorText("Seçili nesneyi varlık olarak kaydet");
        const Nebula::Entity* entity = c.scene.Find(c.selection.entity);
        ImGui::BeginDisabled(!entity);
        if (entity && !m_saveName[0])
        {
            const size_t n = std::min(entity->name.size(), sizeof(m_saveName) - 1);
            std::copy_n(entity->name.data(), n, m_saveName);
            m_saveName[n] = 0;
        }
        ImGui::InputText("Ad", m_saveName, sizeof(m_saveName));
        ImGui::InputText("Kategori", m_saveCategory, sizeof(m_saveCategory));
        if (ImGui::Button("Kaydet", ImVec2(-FLT_MIN, 0)) && entity)
        {
            Nebula::ObjectAsset a = Nebula::ObjectAssetLibrary::FromEntity(*entity, m_saveName, m_saveCategory);
            std::error_code ec;
            std::filesystem::create_directories(std::filesystem::u8path(assetDirectory), ec);
            a.path = (std::filesystem::u8path(assetDirectory) / std::filesystem::u8path(a.id + Nebula::ObjectAssetLibrary::Extension)).u8string();
            std::string error;
            if (Nebula::ObjectAssetLibrary::SaveFile(a, a.path, &error))
            {
                m_status = "Kaydedildi: " + a.path;
                m_selected = a.id;
                m_category = a.category;
                lib.Add(std::move(a));
                m_saveName[0] = 0;
            }
            else m_status = error;
        }
        ImGui::EndDisabled();
        if (!entity) ImGui::TextDisabled("Sahnede bir nesne seçin.");
        if (ImGui::Button("Klasörden yeniden yükle", ImVec2(-FLT_MIN, 0)))
        {
            std::vector<std::string> errors;
            const size_t n = lib.LoadDirectory(assetDirectory, &errors);
            m_status = std::to_string(n) + " varlık okundu" + (errors.empty() ? "." : ", hata: " + errors.front());
        }
        if (!m_status.empty()) ImGui::TextWrapped("%s", m_status.c_str());
        ImGui::EndChild();
        ImGui::End();
    }
}

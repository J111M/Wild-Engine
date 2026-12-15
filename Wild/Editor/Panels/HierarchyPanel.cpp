#include "Editor/Panels/HierarchyPanel.hpp"

#include "Core/Engine.hpp"
#include "Core/Transform.hpp"
#include "Editor/EditorWidgets.hpp"
#include "Renderer/Resources/LightTypes.hpp"
#include "Renderer/Resources/Mesh.hpp"
#include "Renderer/Resources/Model.hpp"
#include "Systems/Physics/PhysicsTypes.hpp"

#include <ImGuizmo.h>
#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace Wild
{
    namespace
    {
        // Row kinds checked in this order, a model root with a mesh is still a model
        const char* EntityIcon(entt::registry& registry, Entity entity, bool hasChildren)
        {
            if (registry.any_of<Model>(entity)) return WD_ICON_MODEL;
            if (registry.any_of<PointLight>(entity)) return WD_ICON_LIGHT;
            if (registry.any_of<DirectionalLight>(entity)) return WD_ICON_SUN;
            if (registry.any_of<MeshComponent>(entity)) return WD_ICON_LAYERS;
            if (hasChildren) return WD_ICON_FOLDER;
            return nullptr;
        }
    } // namespace

    const char* EntityDisplayLabel(entt::registry& registry, Entity entity)
    {
        Transform* transform = registry.try_get<Transform>(entity);
        if (transform && !transform->Name.empty()) return transform->Name.c_str();

        if (registry.any_of<Model>(entity)) return "Model";
        if (registry.any_of<PointLight>(entity)) return "Point Light";
        if (registry.any_of<DirectionalLight>(entity)) return "Directional Light";
        if (registry.any_of<MeshComponent>(entity)) return "Mesh";
        if (registry.any_of<RigidBody>(entity)) return "Physics Body";
        if (transform && !transform->GetChildren().empty()) return "Group";
        return "Empty Entity";
    }

    void HierarchyPanel::ExpandAncestors(entt::registry& registry, Entity entity)
    {
        auto* transform = registry.try_get<Transform>(entity);
        while (transform && transform->HasParent())
        {
            Entity parent = transform->GetParent();
            if (!registry.valid(parent)) break;

            m_open.insert(entt::to_integral(parent));
            transform = registry.try_get<Transform>(parent);
        }
    }

    // Returns true when the entity or something below it is in the list, rows of non matching branches are dropped again
    bool HierarchyPanel::AppendEntity(entt::registry& registry, Entity entity, int depth, const char* filter)
    {
        auto& transform = registry.get<Transform>(entity);
        auto& children = transform.GetChildren();
        const bool searching = filter[0] != '\0';

        const bool selfMatches = !searching || EditorWidgets::ContainsText(EntityDisplayLabel(registry, entity), filter);

        const size_t index = m_rows.size();
        m_rows.push_back({entity, depth, static_cast<uint32_t>(children.size()), false});

        bool childMatches = false;
        const bool descend = searching || m_open.count(entt::to_integral(entity)) != 0;
        if (descend)
        {
            for (Entity child : children)
            {
                if (registry.valid(child) && registry.all_of<Transform>(child))
                    childMatches |= AppendEntity(registry, child, depth + 1, filter);
            }
        }

        if (searching && !selfMatches && !childMatches)
        {
            m_rows.resize(index);
            return false;
        }

        m_rows[index].expanded = searching ? childMatches : descend && !children.empty();
        return true;
    }

    void HierarchyPanel::DrawRow(entt::registry& registry, const Row& row, int index, float rowHeight, bool searching)
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        const ImVec2 pos = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x;

        drawList->AddRectFilled(pos,
                                ImVec2(pos.x + width, pos.y + rowHeight),
                                ImGui::GetColorU32(index % 2 == 0 ? ImGuiCol_TableRowBg : ImGuiCol_TableRowBgAlt));

        const bool selected = m_state.selectedEntity == row.entity;
        ImGui::PushID(static_cast<int>(entt::to_integral(row.entity))); // Entity id, names can repeat
        ImGui::Selectable("##row", selected, ImGuiSelectableFlags_None, ImVec2(0.0f, rowHeight));

        const float fontSize = ImGui::GetFontSize();
        const float indent = fontSize * 1.1f;
        const float arrowLeft = pos.x + style.FramePadding.x + row.depth * indent;
        const bool hasChildren = row.childCount > 0;

        const float mouseX = ImGui::GetMousePos().x;
        const bool onArrow = hasChildren && mouseX >= arrowLeft && mouseX < arrowLeft + indent + 2.0f;

        const bool hovered = ImGui::IsItemHovered();
        if (ImGui::IsItemClicked(ImGuiMouseButton_Left))
        {
            if (onArrow)
            {
                if (!searching)
                {
                    const uint32_t key = entt::to_integral(row.entity);
                    if (!m_open.erase(key)) m_open.insert(key);
                }
            }
            else
            {
                m_state.selectedEntity = row.entity;
                m_lastSelected = row.entity; // Chosen here, no need to scroll to it
            }
        }
        if (hasChildren && !searching && hovered && !onArrow && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
        {
            const uint32_t key = entt::to_integral(row.entity);
            if (!m_open.erase(key)) m_open.insert(key);
        }

        const char* label = EntityDisplayLabel(registry, row.entity);

        if (ImGui::BeginPopupContextItem())
        {
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, m_itemSpacing); // Menus keep the normal spacing
            if (ImGui::MenuItem("Save as Prefab..."))
            {
                m_prefabSaveTarget = row.entity;

                // The label becomes a file name
                char fileName[128];
                snprintf(fileName, sizeof(fileName), "%s", label);
                for (char* c = fileName; *c; ++c)
                    if (strchr("\\/:*?\"<>|", *c)) *c = '_';
#ifdef ASSETS_SOURCE_DIR
                snprintf(m_prefabPathBuffer, sizeof(m_prefabPathBuffer), ASSETS_SOURCE_DIR "/Prefabs/%s.prefab", fileName);
#else
                snprintf(m_prefabPathBuffer, sizeof(m_prefabPathBuffer), "Assets/Prefabs/%s.prefab", fileName);
#endif
                m_openSaveAsPrefabPopup = true;
            }
            ImGui::PopStyleVar();
            ImGui::EndPopup();
        }
        ImGui::PopID();

        const ImU32 textColor = ImGui::GetColorU32(ImGuiCol_Text);
        const ImU32 mutedColor = ImGui::GetColorU32(ImGuiCol_TextDisabled);
        const float textY = pos.y + (rowHeight - fontSize) * 0.5f;
        const float centerY = pos.y + rowHeight * 0.5f;
        ImFont* font = ImGui::GetFont();

        if (hasChildren)
        {
            const float half = fontSize * 0.26f;
            const float cx = arrowLeft + indent * 0.5f;
            if (row.expanded)
                drawList->AddTriangleFilled(ImVec2(cx - half, centerY - half * 0.6f),
                                            ImVec2(cx + half, centerY - half * 0.6f),
                                            ImVec2(cx, centerY + half * 0.9f),
                                            mutedColor);
            else
                drawList->AddTriangleFilled(ImVec2(cx - half * 0.6f, centerY - half),
                                            ImVec2(cx - half * 0.6f, centerY + half),
                                            ImVec2(cx + half * 0.9f, centerY),
                                            mutedColor);
        }

        float x = arrowLeft + indent + 2.0f;

        const float iconSlot = fontSize * 1.4f;
        const char* icon = EntityIcon(registry, row.entity, hasChildren);
        if (icon)
        {
            if (EditorIconsLoaded())
            {
                const float iconWidth = ImGui::CalcTextSize(icon).x;
                drawList->AddText(ImVec2(x + (iconSlot - iconWidth) * 0.5f, textY), selected ? textColor : mutedColor, icon);
            }
        }
        else
        {
            drawList->AddCircle(ImVec2(x + iconSlot * 0.5f, centerY), fontSize * 0.2f, mutedColor, 12, 1.0f);
        }
        x += iconSlot + 4.0f;

        float labelRight = pos.x + width - style.FramePadding.x;
        if (hasChildren)
        {
            char count[16];
            snprintf(count, sizeof(count), "%u", row.childCount);
            const float countWidth = ImGui::CalcTextSize(count).x;
            drawList->AddText(ImVec2(labelRight - countWidth, textY), mutedColor, count);
            labelRight -= countWidth + 8.0f;
        }

        const ImVec4 clip(x, pos.y, labelRight, pos.y + rowHeight);
        drawList->AddText(font, fontSize, ImVec2(x, textY), textColor, label, nullptr, 0.0f, &clip);
    }

    void HierarchyPanel::OnRender()
    {
        auto& registry = engine.GetECS()->GetRegistry();

        EditorWidgets::SearchField("OutlinerSearch", m_search, sizeof(m_search), "Search entities...");
        const bool searching = m_search[0] != '\0';

        // Selection changed from outside (viewport picking), open its parents and bring it into view once
        if (m_state.selectedEntity != m_lastSelected)
        {
            m_lastSelected = m_state.selectedEntity;
            if (m_lastSelected != entt::null && registry.valid(m_lastSelected) && registry.all_of<Transform>(m_lastSelected))
            {
                ExpandAncestors(registry, m_lastSelected);
                m_scrollTarget = m_lastSelected;
            }
        }

        m_rows.clear();
        registry.view<Transform>().each([&](auto entity, Transform& transform) {
            if (!transform.HasParent()) AppendEntity(registry, entity, 0, m_search);
        });

        m_itemSpacing = ImGui::GetStyle().ItemSpacing;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f)); // Rows tile exactly, the clipper relies on it
        ImGui::BeginChild("##OutlinerTree", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);

        const float rowHeight = ImGui::GetFrameHeight();

        if (m_scrollTarget != entt::null)
        {
            auto it = std::find_if(m_rows.begin(), m_rows.end(), [&](const Row& row) { return row.entity == m_scrollTarget; });
            if (it != m_rows.end())
            {
                const float rowTop = static_cast<float>(it - m_rows.begin()) * rowHeight;
                const float viewHeight = ImGui::GetWindowHeight();
                if (rowTop < ImGui::GetScrollY() || rowTop + rowHeight > ImGui::GetScrollY() + viewHeight)
                    ImGui::SetScrollY(std::max(0.0f, rowTop - (viewHeight - rowHeight) * 0.5f));
            }
            m_scrollTarget = entt::null;
        }

        if (m_rows.empty())
        {
            if (searching) ImGui::TextDisabled("No entities match \"%s\"", m_search);
            else ImGui::TextDisabled("The scene is empty");
        }

        const ImVec2 listOrigin = ImGui::GetCursorScreenPos();
        const float listWidth = ImGui::GetContentRegionAvail().x;

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(m_rows.size()), rowHeight);
        while (clipper.Step())
        {
            for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i)
                DrawRow(registry, m_rows[i], i, rowHeight, searching);
        }

        // Keep the stripes going below the last row
        if (!m_rows.empty())
        {
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            const float bottom = ImGui::GetWindowPos().y + ImGui::GetWindowHeight();
            int index = static_cast<int>(m_rows.size());
            for (float y = listOrigin.y + index * rowHeight; y < bottom; y += rowHeight, ++index)
            {
                drawList->AddRectFilled(ImVec2(listOrigin.x, y),
                                        ImVec2(listOrigin.x + listWidth, y + rowHeight),
                                        ImGui::GetColorU32(index % 2 == 0 ? ImGuiCol_TableRowBg : ImGuiCol_TableRowBgAlt));
            }
        }

        // Clicking empty space clears the selection
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered() &&
            !ImGuizmo::IsOver())
        {
            m_state.selectedEntity = entt::null;
        }

        ImGui::EndChild();
        ImGui::PopStyleVar();

        if (m_openSaveAsPrefabPopup)
        {
            ImGui::OpenPopup("Save as Prefab");
            m_openSaveAsPrefabPopup = false;
        }
        DrawSaveAsPrefabPopup();
    }

    void HierarchyPanel::DrawSaveAsPrefabPopup()
    {
        if (ImGui::BeginPopupModal("Save as Prefab", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::SetNextItemWidth(300.0f);
            ImGui::InputText("##PrefabPath", m_prefabPathBuffer, sizeof(m_prefabPathBuffer));

            auto& registry = engine.GetECS()->GetRegistry();
            bool validTarget = registry.valid(m_prefabSaveTarget);

            ImGui::BeginDisabled(!validTarget);
            if (ImGui::Button("Save"))
            {
                engine.GetSceneSerializer()->SavePrefab(m_prefabSaveTarget, m_prefabPathBuffer);
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();

            ImGui::SameLine();
            if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();

            ImGui::EndPopup();
        }
    }
} // namespace Wild

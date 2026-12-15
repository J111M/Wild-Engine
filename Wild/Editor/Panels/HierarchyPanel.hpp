#pragma once

#include "Editor/EditorIcons.hpp"
#include "Editor/EditorPanel.hpp"
#include "Editor/EditorState.hpp"

#include <entt/entt.hpp>

#include <cstdint>
#include <unordered_set>
#include <vector>

namespace Wild
{
    // Name shown for an entity in the editor, entities without a name get a label from their components (never allocates)
    const char* EntityDisplayLabel(entt::registry& registry, Entity entity);

    class HierarchyPanel final : public EditorPanel
    {
      public:
        explicit HierarchyPanel(EditorState& state) : m_state(state) {}

        const char* Name() const override { return "Scene Outliner"; }
        const char* Icon() const override { return WD_ICON_LIST; }
        const char* Category() const override { return "Core"; }
        ImGuiWindowFlags WindowFlags() const override { return ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse; }
        void OnRender() override;

      private:
        // One visible line of the tree, rebuilt every frame so the list clipper can skip rows outside the view
        struct Row
        {
            Entity entity;
            int depth;
            uint32_t childCount;
            bool expanded;
        };

        bool AppendEntity(entt::registry& registry, Entity entity, int depth, const char* filter);
        void DrawRow(entt::registry& registry, const Row& row, int index, float rowHeight, bool searching);
        void ExpandAncestors(entt::registry& registry, Entity entity);
        void DrawSaveAsPrefabPopup();

        EditorState& m_state;
        std::vector<Row> m_rows;
        std::unordered_set<uint32_t> m_open; // User expanded nodes, search never touches it
        char m_search[128]{};
        ImVec2 m_itemSpacing{};
        Entity m_lastSelected = entt::null;
        Entity m_scrollTarget = entt::null;
        Entity m_prefabSaveTarget = entt::null;
        bool m_openSaveAsPrefabPopup = false;
#ifdef ASSETS_SOURCE_DIR
        char m_prefabPathBuffer[260] = ASSETS_SOURCE_DIR "/Prefabs/Prefab.prefab";
#else
        char m_prefabPathBuffer[260] = "Assets/Prefabs/Prefab.prefab";
#endif
    };
} // namespace Wild

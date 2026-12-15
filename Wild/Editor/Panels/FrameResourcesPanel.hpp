#pragma once

#include "Editor/EditorIcons.hpp"
#include "Editor/EditorPanel.hpp"
#include "Editor/EditorState.hpp"

#include <memory>
#include <string>
#include <vector>

namespace Wild
{
    class TexturePreview;
    struct PreviewSource;

    // Live thumbnails of the textures the render graph used this frame
    class FrameResourcesPanel final : public EditorPanel
    {
      public:
        FrameResourcesPanel(EditorState& state) : m_state(state) {}

        const char* Name() const override { return "Frame"; }
        const char* Icon() const override { return WD_ICON_LAYERS; }
        const char* Category() const override { return "Debug"; }
        void OnRender() override;

      private:
        enum class Group
        {
            All,
            RenderGraph,
            Persistent
        };

        // Called by the renderer every frame, also while this tab is hidden
        void SyncViewport();
        void ClearViewport();

        void DrawToolbar(TexturePreview& preview);
        void DrawGrid(TexturePreview& preview);
        void DrawCells(TexturePreview& preview, const std::vector<const PreviewSource*>& sources);
        void DrawCell(TexturePreview& preview, const PreviewSource& source);
        void DrawDetails(TexturePreview& preview);

        EditorState& m_state;

        char m_search[128] = {};
        Group m_group = Group::All;

        ImTextureID m_published{}; // What this panel last put in state.preview
        bool m_focused = false;
        bool m_hooked = false;

        // Lets the renderer callback notice the panel is gone
        std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    };
} // namespace Wild

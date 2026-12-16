#pragma once

#include "Editor/EditorIcons.hpp"
#include "Editor/EditorPanel.hpp"
#include "Editor/EditorState.hpp"

namespace Wild
{
    class ViewportPanel final : public EditorPanel
    {
      public:
        ViewportPanel(EditorState& state, bool& fullscreen) : m_state(state), m_fullscreen(fullscreen) {}

        const char* Name() const override { return "Viewport"; }
        const char* Icon() const override { return WD_ICON_CAMERA; }
        const char* Category() const override { return "Core"; }
        void OnRender() override;

        ImGuiWindowFlags WindowFlags() const override
        { return ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse; }
        bool NoPadding() const override { return true; }

        void SetTexture(ImTextureID texture) { m_texture = texture; }

      private:
        void DrawPreview(const ImVec2& pos, const ImVec2& size);
        void DrawPreviewImage(const ImVec2& areaMin, const ImVec2& areaMax, const ImVec2& fitSize);
        void DrawGizmoToolbar();
        void DrawFpsOverlay(const ImVec2& pos, float width, float topOffset);

        void SpawnDroppedModel(const char* assetPath);
        void SpawnDroppedPrefab(const char* assetPath);
        void TryPickEntity();

        EditorState& m_state;
        bool& m_fullscreen; // Owned by ImguiCore, the tools button turns it on
        ImTextureID m_texture{};
        bool m_pointerOverTools = false;
        float m_toolsBottom = 0.0f; // Below the top of the image, where the fps text starts

        // Kept when another texture is picked so the same spot can be compared, reset when the scene is back
        float m_previewZoom = 1.0f;
        ImVec2 m_previewCenter{0.5f, 0.5f}; // Image position shown in the middle of the viewport, 0 to 1
    };
} // namespace Wild

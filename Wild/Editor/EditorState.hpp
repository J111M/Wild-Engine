#pragma once

#include "Core/ECS.hpp"

#include <imgui.h>
#include <ImGuizmo.h>

#include <string>

namespace Wild
{
    // Flags the renderer is free to read, the Debug panel writes them.
    struct EditorDebugFlags
    {
        bool showColliders = false;
        bool masterDebugDraw = true;
    };

    // Texture shown in the viewport instead of the scene, set by the Frame panel
    struct ViewportPreview
    {
        ImTextureID texture{}; // Empty shows the scene
        ImVec2 size{};
        std::string label;

        bool IsActive() const { return texture != ImTextureID{}; }
    };

    // State shared between panels (selection, gizmo settings, viewport rect).
    struct EditorState
    {
        Entity selectedEntity = entt::null;

        ImGuizmo::OPERATION gizmoOperation = ImGuizmo::TRANSLATE;
        ImGuizmo::MODE gizmoMode = ImGuizmo::WORLD;

        ImVec2 viewportPos{};
        ImVec2 viewportSize{};
        bool viewportHovered = false;

        bool snapEnabled = false;
        float snapTranslation = 0.5f;
        float snapRotation = 15.0f; // Degrees
        float snapScale = 0.1f;

        ViewportPreview preview{};
        bool closePreview = false; // Set by the viewport, cleared by the Frame panel

        EditorDebugFlags debug{};
    };
} // namespace Wild

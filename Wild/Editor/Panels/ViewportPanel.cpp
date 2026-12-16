#include "Editor/Panels/ViewportPanel.hpp"

#include "Core/Camera.hpp"
#include "Core/Engine.hpp"
#include "Core/Guid.hpp"
#include "Editor/EditorIcons.hpp"
#include "Editor/EditorWidgets.hpp"
#include "Renderer/Resources/Mesh.hpp"
#include "Renderer/Resources/Model.hpp"
#include "Tools/AssetNaming.hpp"
#include "Tools/Log.hpp"

#include <ImGuizmo.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <limits>

namespace Wild
{
    namespace
    {
        // Not in EditorIcons.hpp: U+E8A7 OpenInNewWindow
        constexpr const char* kIconFullscreen = "\xEE\xA2\xA7";

        constexpr float kToolPadding = 4.0f;
        constexpr float kToolSpacing = 2.0f;
        constexpr float kToolMargin = 8.0f;
        constexpr float kSnapComboWidth = 66.0f;

        // 1x fits the texture in the viewport, the limits mirror each other so 1x sits in the middle of the slider
        constexpr float kMinPreviewZoom = 0.1f;
        constexpr float kMaxPreviewZoom = 10.0f;
        constexpr float kZoomSliderWidth = 160.0f;

        float ToolSize() { return ImGui::GetFrameHeight() + 4.0f; }

        float ToolWidth(const char* fallback)
        {
            if (EditorIconsLoaded()) return ToolSize();
            return std::max(ToolSize(), ImGui::CalcTextSize(fallback).x + 12.0f);
        }

        // Square button on the translucent tool background, the active one is teal
        bool ToolButton(const char* id, const char* icon, const char* fallback, const char* tooltip, bool active)
        {
            const ImVec4 accent = ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive);
            ImGui::PushID(id);
            ImGui::PushStyleColor(ImGuiCol_Button, active ? accent : ImVec4(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, active ? accent : ImVec4(1, 1, 1, 0.12f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, active ? accent : ImVec4(1, 1, 1, 0.18f));

            const bool pressed = ImGui::Button(EditorIconsLoaded() ? icon : fallback, ImVec2(ToolWidth(fallback), ToolSize()));

            ImGui::PopStyleColor(3);
            if (tooltip) ImGui::SetItemTooltip("%s", tooltip);
            ImGui::PopID();
            return pressed;
        }

        void ToolBackground(const ImVec2& min, const ImVec2& max)
        {
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            drawList->AddRectFilled(min, max, IM_COL32(16, 16, 18, 190), 4.0f);
            drawList->AddRect(min, max, IM_COL32(255, 255, 255, 18), 4.0f);
        }

        // Dropdown of preset snap steps, any other current value stays selectable by showing as the preview
        void SnapCombo(const char* id, const char* icon, const char* fallback, const char* tooltip, float& value,
                       const float* presets, int presetCount)
        {
            char preview[32];
            snprintf(preview, sizeof(preview), "%s %g", EditorIconsLoaded() ? icon : fallback, value);

            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6.0f, (ToolSize() - ImGui::GetFontSize()) * 0.5f));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(1, 1, 1, 0.06f));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(1, 1, 1, 0.12f));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(1, 1, 1, 0.16f));

            ImGui::SetNextItemWidth(kSnapComboWidth);
            if (ImGui::BeginCombo(id, preview, ImGuiComboFlags_NoArrowButton))
            {
                for (int i = 0; i < presetCount; i++)
                {
                    char item[16];
                    snprintf(item, sizeof(item), "%g", presets[i]);
                    if (ImGui::Selectable(item, value == presets[i])) value = presets[i];
                }
                ImGui::EndCombo();
            }

            ImGui::PopStyleColor(3);
            ImGui::PopStyleVar();
            ImGui::SetItemTooltip("%s", tooltip);
        }

        // Möller-Trumbore ray/triangle test, world-space in, world-space out.
        bool RayIntersectsTriangle(const glm::vec3& origin, const glm::vec3& dir, const glm::vec3& a, const glm::vec3& b,
                                   const glm::vec3& c, float& outT)
        {
            constexpr float kEpsilon = 1e-6f;

            glm::vec3 edge1 = b - a;
            glm::vec3 edge2 = c - a;
            glm::vec3 h = glm::cross(dir, edge2);
            float det = glm::dot(edge1, h);
            if (std::abs(det) < kEpsilon) return false;

            float invDet = 1.0f / det;
            glm::vec3 s = origin - a;
            float u = invDet * glm::dot(s, h);
            if (u < 0.0f || u > 1.0f) return false;

            glm::vec3 q = glm::cross(s, edge1);
            float v = invDet * glm::dot(dir, q);
            if (v < 0.0f || u + v > 1.0f) return false;

            float t = invDet * glm::dot(edge2, q);
            if (t <= kEpsilon) return false;

            outT = t;
            return true;
        }

        Entity PickEntityAtRay(entt::registry& registry, const glm::vec3& rayOrigin, const glm::vec3& rayDir)
        {
            Entity closest = entt::null;
            float closestT = std::numeric_limits<float>::max();

            for (auto entity : registry.view<MeshComponent, Transform>())
            {
                auto& meshComponent = registry.get<MeshComponent>(entity);
                if (!meshComponent.mesh) continue;

                const glm::mat4& worldMatrix = registry.get<Transform>(entity).GetWorldMatrix();

                const auto& positions = meshComponent.mesh->GetCollisionPositions();
                const auto& indices = meshComponent.mesh->GetCollisionIndices();

                for (size_t i = 0; i + 2 < indices.size(); i += 3)
                {
                    glm::vec3 a = glm::vec3(worldMatrix * glm::vec4(positions[indices[i]], 1.0f));
                    glm::vec3 b = glm::vec3(worldMatrix * glm::vec4(positions[indices[i + 1]], 1.0f));
                    glm::vec3 c = glm::vec3(worldMatrix * glm::vec4(positions[indices[i + 2]], 1.0f));

                    float t;
                    if (RayIntersectsTriangle(rayOrigin, rayDir, a, b, c, t) && t < closestT)
                    {
                        closestT = t;
                        closest = entity;
                    }
                }
            }

            return closest;
        }

        // Dropped assets spawn a little in front of the camera
        void PlaceInFrontOfCamera(Transform& transform)
        {
            const Camera& camera = engine.GetCamera();

            const glm::mat4& view = camera.GetView();
            glm::vec3 forward = -glm::normalize(glm::vec3(view[0][2], view[1][2], view[2][2]));
            transform.SetPosition(camera.GetPosition() + forward * 10.0f);
        }
    } // namespace

    void ViewportPanel::OnRender()
    {
        const ImVec2 available = ImGui::GetContentRegionAvail();
        const bool previewing = m_state.preview.IsActive();

        m_pointerOverTools = false;
        m_state.viewportHovered = false;

        if ((!m_texture && !previewing) || available.x <= 1.0f || available.y <= 1.0f)
        {
            m_state.viewportSize = ImVec2(0.0f, 0.0f);
            ImVec2 contentMin = ImGui::GetCursorStartPos();
            ImGui::SetCursorPos(ImVec2(contentMin.x + 12.0f, contentMin.y + 40.0f));
            ImGui::TextDisabled("Waiting for the renderer's composite texture...");
            return;
        }

        // Keeps the full panel size while previewing so the camera aspect does not jump
        m_state.viewportPos = ImGui::GetCursorScreenPos();
        m_state.viewportSize = available;

        if (previewing)
        {
            DrawPreview(m_state.viewportPos, available);
            m_state.viewportHovered = ImGui::IsWindowHovered();
            return;
        }

        m_previewZoom = 1.0f;
        m_previewCenter = ImVec2(0.5f, 0.5f);

        ImGui::Image(m_texture, available);
        m_state.viewportHovered = ImGui::IsItemHovered();

        // Models and prefabs dragged from the Assets panel spawn in the scene
        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("WILD_MODEL_ASSET"))
                SpawnDroppedModel(static_cast<const char*>(payload->Data));
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("WILD_PREFAB_ASSET"))
                SpawnDroppedPrefab(static_cast<const char*>(payload->Data));

            ImGui::EndDragDropTarget();
        }

        // The tools are submitted after the image and overlap it, they are checked by rectangle below
        DrawGizmoToolbar();
        DrawFpsOverlay(m_state.viewportPos, available.x, m_toolsBottom);

        // Click-to-select, but not when that click is on a tool or grabbing the gizmo
        if (m_state.viewportHovered && !m_pointerOverTools && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            !ImGuizmo::IsOver() && !ImGuizmo::IsUsing())
            TryPickEntity();
    }

    void ViewportPanel::DrawPreview(const ImVec2& pos, const ImVec2& size)
    {
        const ImGuiStyle& style = ImGui::GetStyle();
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const bool icons = EditorIconsLoaded();

        const float barHeight = ImGui::GetFrameHeight() + 6.0f;
        const ImVec2 barMax(pos.x + size.x, pos.y + barHeight);
        const ImVec2 areaMin(pos.x, pos.y + barHeight);
        const ImVec2 areaMax(pos.x + size.x, pos.y + size.y);

        drawList->AddRectFilled(areaMin, areaMax, IM_COL32(12, 12, 13, 255));
        drawList->AddRectFilled(pos, barMax, ImGui::GetColorU32(ImGuiCol_MenuBarBg));
        drawList->AddLine(ImVec2(pos.x, barMax.y - 0.5f), ImVec2(barMax.x, barMax.y - 0.5f), ImGui::GetColorU32(ImGuiCol_Border));

        // Letterboxed to the texture's own aspect
        const ImVec2 areaSize(areaMax.x - areaMin.x, areaMax.y - areaMin.y);
        ImVec2 imageSize = areaSize;
        const ImVec2 sourceSize = m_state.preview.size;
        if (sourceSize.x > 0.0f && sourceSize.y > 0.0f && areaSize.x > 0.0f && areaSize.y > 0.0f)
        {
            const float scale = std::min(areaSize.x / sourceSize.x, areaSize.y / sourceSize.y);
            imageSize = ImVec2(sourceSize.x * scale, sourceSize.y * scale);
        }
        if (imageSize.x >= 1.0f && imageSize.y >= 1.0f) DrawPreviewImage(areaMin, areaMax, imageSize);

        const char* backLabel = icons ? WD_ICON_BACK "  Back to scene" : "Back to scene";
        const float backWidth = ImGui::CalcTextSize(backLabel).x + style.FramePadding.x * 2.0f;
        const float zoomTextWidth = ImGui::CalcTextSize("10.00x").x + style.ItemSpacing.x;
        const float controlsWidth = kZoomSliderWidth + zoomTextWidth + backWidth;
        const float buttonHeight = ImGui::GetFrameHeight();
        const float buttonY = pos.y + (barHeight - buttonHeight) * 0.5f;

        const float textY = pos.y + (barHeight - ImGui::GetFontSize()) * 0.5f;
        drawList->PushClipRect(ImVec2(pos.x, pos.y), ImVec2(barMax.x - controlsWidth - 16.0f, barMax.y), true);
        drawList->AddText(ImVec2(pos.x + 10.0f, textY), ImGui::GetColorU32(ImGuiCol_Text), m_state.preview.label.c_str());
        drawList->PopClipRect();

        ImGui::SetCursorScreenPos(ImVec2(barMax.x - controlsWidth - 6.0f, buttonY));
        ImGui::SetNextItemWidth(kZoomSliderWidth);
        ImGui::SliderFloat("##PreviewZoom",
                           &m_previewZoom,
                           kMinPreviewZoom,
                           kMaxPreviewZoom,
                           "",
                           ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp);
        ImGui::SetItemTooltip("Zoom\nScroll over the texture to zoom, drag to move it, double-click for 1x");

        char zoomText[16];
        snprintf(zoomText, sizeof(zoomText), "%.2fx", m_previewZoom);
        drawList->AddText(ImVec2(barMax.x - controlsWidth + kZoomSliderWidth, textY), ImGui::GetColorU32(ImGuiCol_Text), zoomText);

        ImGui::SetCursorScreenPos(ImVec2(barMax.x - backWidth - 6.0f, buttonY));
        if (ImGui::Button(backLabel, ImVec2(backWidth, buttonHeight))) m_state.closePreview = true;

        DrawFpsOverlay(pos, size.x, barHeight);
    }

    void ViewportPanel::DrawPreviewImage(const ImVec2& areaMin, const ImVec2& areaMax, const ImVec2& fitSize)
    {
        const ImGuiIO& io = ImGui::GetIO();
        const ImVec2 areaSize(areaMax.x - areaMin.x, areaMax.y - areaMin.y);
        const ImVec2 areaCenter(areaMin.x + areaSize.x * 0.5f, areaMin.y + areaSize.y * 0.5f);

        ImGui::SetCursorScreenPos(areaMin);
        ImGui::InvisibleButton("##PreviewArea", areaSize);

        if (ImGui::IsItemHovered())
        {
            if (io.MouseWheel != 0.0f)
            {
                // Keeps the texel under the mouse in place
                const float zoom = std::clamp(m_previewZoom * std::pow(1.2f, io.MouseWheel), kMinPreviewZoom, kMaxPreviewZoom);
                const float shift = 1.0f / m_previewZoom - 1.0f / zoom;
                m_previewCenter.x += (io.MousePos.x - areaCenter.x) / fitSize.x * shift;
                m_previewCenter.y += (io.MousePos.y - areaCenter.y) / fitSize.y * shift;
                m_previewZoom = zoom;
            }
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) m_previewZoom = 1.0f;
        }

        const ImVec2 size(fitSize.x * m_previewZoom, fitSize.y * m_previewZoom);
        if (ImGui::IsItemActive())
        {
            m_previewCenter.x -= io.MouseDelta.x / size.x;
            m_previewCenter.y -= io.MouseDelta.y / size.y;
        }

        // Centred while it fits, otherwise its edges can't be dragged into the area
        const auto limit = [](float center, float area, float image) {
            if (image <= area) return 0.5f;
            const float half = area / image * 0.5f;
            return std::clamp(center, half, 1.0f - half);
        };
        m_previewCenter = ImVec2(limit(m_previewCenter.x, areaSize.x, size.x), limit(m_previewCenter.y, areaSize.y, size.y));

        const ImVec2 imageMin(areaCenter.x - m_previewCenter.x * size.x, areaCenter.y - m_previewCenter.y * size.y);

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->PushClipRect(areaMin, areaMax, true);
        drawList->AddImage(m_state.preview.texture, imageMin, ImVec2(imageMin.x + size.x, imageMin.y + size.y));
        drawList->PopClipRect();
    }

    void ViewportPanel::SpawnDroppedModel(const char* assetPath)
    {
        auto ecs = engine.GetECS();
        engine.GetUndoSystem()->BeginEdit();

        auto entity = ecs->CreateEntity();
        ecs->AddComponent<Guid>(entity, GenerateGuid());
        ecs->AddComponent<SceneObject>(entity);
        auto& transform = ecs->AddComponent<Transform>(entity, glm::vec3(0.0f), entity);
        transform.Name = AssetDisplayName(assetPath);

        PlaceInFrontOfCamera(transform);

        ecs->AddComponent<Model>(entity, std::filesystem::path(assetPath), entity);

        m_state.selectedEntity = entity;
        engine.GetUndoSystem()->CommitEdit();

        WD_INFO("Spawned model from asset drop: {}", assetPath);
    }

    void ViewportPanel::SpawnDroppedPrefab(const char* assetPath)
    {
        auto ecs = engine.GetECS();
        engine.GetUndoSystem()->BeginEdit();

        Entity entity = engine.GetSceneSerializer()->InstantiatePrefab(std::filesystem::path(assetPath));
        if (entity == entt::null)
        {
            engine.GetUndoSystem()->CommitEdit();
            return;
        }

        PlaceInFrontOfCamera(ecs->GetComponent<Transform>(entity));

        m_state.selectedEntity = entity;
        engine.GetUndoSystem()->CommitEdit();

        WD_INFO("Spawned prefab from asset drop: {}", assetPath);
    }

    void ViewportPanel::TryPickEntity()
    {
        if (m_state.viewportSize.x <= 0.0f || m_state.viewportSize.y <= 0.0f) return;

        auto ecs = engine.GetECS();
        const Camera& camera = engine.GetCamera();

        ImVec2 mousePos = ImGui::GetMousePos();
        glm::vec2 localMouse(mousePos.x - m_state.viewportPos.x, mousePos.y - m_state.viewportPos.y);

        glm::vec2 ndc;
        ndc.x = (localMouse.x / m_state.viewportSize.x) * 2.0f - 1.0f;
        ndc.y = 1.0f - (localMouse.y / m_state.viewportSize.y) * 2.0f;

        glm::mat4 invViewProj = glm::inverse(camera.GetProjection() * camera.GetView());

        // GLM_FORCE_DEPTH_ZERO_TO_ONE (see Camera.hpp) means NDC z runs [0,1], not [-1,1]
        glm::vec4 nearPoint = invViewProj * glm::vec4(ndc.x, ndc.y, 0.0f, 1.0f);
        glm::vec4 farPoint = invViewProj * glm::vec4(ndc.x, ndc.y, 0.5f, 1.0f);
        nearPoint /= nearPoint.w;
        farPoint /= farPoint.w;

        glm::vec3 rayOrigin = glm::vec3(nearPoint);
        glm::vec3 rayDir = glm::normalize(glm::vec3(farPoint) - glm::vec3(nearPoint));

        // Clicking empty space clears the selection, same as the Hierarchy panel does
        m_state.selectedEntity = PickEntityAtRay(ecs->GetRegistry(), rayOrigin, rayDir);
    }

    void ViewportPanel::DrawGizmoToolbar()
    {
        const float toolSize = ToolSize();
        const ImVec2 origin = m_state.viewportPos;

        // Left, vertical: transform tools and the space toggle
        {
            const float width = ToolWidth("Rotate") + kToolPadding * 2.0f;
            const float height = toolSize * 4.0f + kToolSpacing * 3.0f + 4.0f + kToolPadding * 2.0f;
            const ImVec2 min(origin.x + kToolMargin, origin.y + kToolMargin);
            const ImVec2 max(min.x + width, min.y + height);
            ToolBackground(min, max);
            m_pointerOverTools |= ImGui::IsMouseHoveringRect(min, max, false);

            auto place = [&](float y) { ImGui::SetCursorScreenPos(ImVec2(min.x + kToolPadding, min.y + kToolPadding + y)); };
            const float step = toolSize + kToolSpacing;

            place(0.0f);
            if (ToolButton("move", WD_ICON_MOVE, "Move", "Move (R)", m_state.gizmoOperation == ImGuizmo::TRANSLATE))
                m_state.gizmoOperation = ImGuizmo::TRANSLATE;
            place(step);
            if (ToolButton("rotate", WD_ICON_ROTATE, "Rotate", "Rotate (T)", m_state.gizmoOperation == ImGuizmo::ROTATE))
                m_state.gizmoOperation = ImGuizmo::ROTATE;
            place(step * 2.0f);
            if (ToolButton("scale", WD_ICON_SCALE, "Scale", "Scale (Y)", m_state.gizmoOperation == ImGuizmo::SCALE))
                m_state.gizmoOperation = ImGuizmo::SCALE;

            const bool world = m_state.gizmoMode == ImGuizmo::WORLD;
            place(step * 3.0f + 4.0f);
            if (ToolButton("space",
                           world ? WD_ICON_GLOBE : WD_ICON_MODEL,
                           world ? "World" : "Local",
                           world ? "World space, click for local" : "Local space, click for world",
                           false))
                m_state.gizmoMode = world ? ImGuizmo::LOCAL : ImGuizmo::WORLD;
        }

        // Right, horizontal: snapping and fullscreen
        {
            const float width = ToolWidth("Snap") + kSnapComboWidth * 3.0f + ToolWidth("Full") + kToolSpacing * 4.0f + kToolPadding * 2.0f;
            const float height = toolSize + kToolPadding * 2.0f;
            const ImVec2 min(origin.x + m_state.viewportSize.x - kToolMargin - width, origin.y + kToolMargin);
            const ImVec2 max(min.x + width, min.y + height);
            ToolBackground(min, max);
            m_pointerOverTools |= ImGui::IsMouseHoveringRect(min, max, false);
            m_toolsBottom = max.y - origin.y;

            static const float translationSteps[] = {0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 5.0f, 10.0f};
            static const float rotationSteps[] = {1.0f, 5.0f, 15.0f, 30.0f, 45.0f, 90.0f};
            static const float scaleSteps[] = {0.01f, 0.05f, 0.1f, 0.25f, 0.5f, 1.0f};

            ImGui::SetCursorScreenPos(ImVec2(min.x + kToolPadding, min.y + kToolPadding));
            if (ToolButton("snap", WD_ICON_SNAP, "Snap", "Snapping (hold Ctrl to flip while dragging)", m_state.snapEnabled))
                m_state.snapEnabled = !m_state.snapEnabled;

            ImGui::SameLine(0.0f, kToolSpacing);
            SnapCombo("##snapMove", WD_ICON_MOVE, "T", "Move snap", m_state.snapTranslation, translationSteps, 7);
            ImGui::SameLine(0.0f, kToolSpacing);
            SnapCombo("##snapRotate", WD_ICON_ROTATE, "R", "Rotation snap, in degrees", m_state.snapRotation, rotationSteps, 6);
            ImGui::SameLine(0.0f, kToolSpacing);
            SnapCombo("##snapScale", WD_ICON_SCALE, "S", "Scale snap", m_state.snapScale, scaleSteps, 6);

            ImGui::SameLine(0.0f, kToolSpacing);
            if (ToolButton("fullscreen", kIconFullscreen, "Full", "Fullscreen viewport (Ctrl+F)", false)) m_fullscreen = true;
        }

        if (m_state.viewportHovered && !ImGuizmo::IsUsing() && !ImGui::IsMouseDown(ImGuiMouseButton_Right))
        {
            if (ImGui::IsKeyPressed(ImGuiKey_R)) m_state.gizmoOperation = ImGuizmo::TRANSLATE;
            if (ImGui::IsKeyPressed(ImGuiKey_T)) m_state.gizmoOperation = ImGuizmo::ROTATE;
            if (ImGui::IsKeyPressed(ImGuiKey_Y)) m_state.gizmoOperation = ImGuizmo::SCALE;
        }
    }

    void ViewportPanel::DrawFpsOverlay(const ImVec2& pos, float width, float topOffset)
    {
        const float fps = ImGui::GetIO().Framerate;
        const float ms = ImGui::GetIO().DeltaTime * 1000.0f;

        char text[64];
        snprintf(text, sizeof(text), "%.1f fps | %.2f ms", fps, ms);

        // Muted unless the frame rate drops
        ImU32 color = ImGui::GetColorU32(ImGuiCol_TextDisabled);
        if (fps < 30.0f) color = IM_COL32(255, 102, 102, 255);
        else if (fps < 55.0f) color = IM_COL32(255, 217, 51, 255);

        const ImVec2 textSize = ImGui::CalcTextSize(text);
        const ImVec2 min(pos.x + width - kToolMargin - textSize.x - 10.0f, pos.y + topOffset + 4.0f);
        const ImVec2 max(pos.x + width - kToolMargin, min.y + textSize.y + 4.0f);

        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(min, max, IM_COL32(16, 16, 18, 210), 3.0f);
        drawList->AddText(ImVec2(min.x + 5.0f, min.y + 2.0f), color, text);
    }
} // namespace Wild

#include "Editor/EditorWidgets.hpp"

#include "Core/Engine.hpp"
#include "Editor/EditorIcons.hpp"
#include "Renderer/Resources/Texture.hpp"

#include <imgui.h>

#include <cctype>

namespace Wild
{
    namespace
    {
        bool TintedDragFloat(const char* id, float& value, float speed, const ImVec4& borderColor, const ImVec4& bgColor)
        {
            ImGui::PushStyleColor(ImGuiCol_Border, borderColor);
            ImGui::PushStyleColor(ImGuiCol_FrameBg, bgColor);
            bool changed = ImGui::DragFloat(id, &value, speed);
            ImGui::PopStyleColor(2);

            if (ImGui::IsItemActivated()) engine.GetUndoSystem()->BeginEdit();
            if (ImGui::IsItemDeactivatedAfterEdit()) engine.GetUndoSystem()->CommitEdit();

            return changed;
        }
    } // namespace

    bool EditorWidgets::DragFloat3Colored(const char* name, glm::vec3& value, float speed)
    {
        ImGui::PushID(name);
        ImGui::BeginGroup();
        ImGui::PushItemWidth((ImGui::CalcItemWidth() - 6.0f) / 4.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.0f);

        bool changed = false;

        changed |= TintedDragFloat("##x", value.x, speed, ImVec4(0.75f, 0.20f, 0.20f, 1.0f), ImVec4(0.20f, 0.05f, 0.05f, 1.0f));
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        changed |= TintedDragFloat("##y", value.y, speed, ImVec4(0.20f, 0.65f, 0.20f, 1.0f), ImVec4(0.05f, 0.20f, 0.05f, 1.0f));
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        changed |= TintedDragFloat("##z", value.z, speed, ImVec4(0.20f, 0.35f, 0.80f, 1.0f), ImVec4(0.05f, 0.05f, 0.20f, 1.0f));

        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        ImGui::TextUnformatted(name);

        ImGui::PopStyleVar();
        ImGui::PopItemWidth();
        ImGui::EndGroup();
        ImGui::PopID();
        return changed;
    }

    void EditorWidgets::TextureImage(Texture* texture, glm::vec2 imageSize)
    {
        if (texture) ImGui::Image((ImTextureID)texture->GetSrv()->GetGpuHandle().ptr, ImVec2(imageSize.x, imageSize.y));
    }

    void EditorWidgets::TextureImage(const std::shared_ptr<Texture>& texture, glm::vec2 imageSize)
    {
        TextureImage(texture.get(), imageSize);
    }

    bool EditorWidgets::SearchField(const char* id, char* buffer, size_t bufferSize, const char* hint)
    {
        ImGui::PushID(id);

        const bool hasText = buffer[0] != '\0';
        const float clearWidth = hasText ? ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x : 0.0f;

        ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - clearWidth);
        bool changed = ImGui::InputTextWithHint("##Search", hint, buffer, bufferSize);

        if (hasText)
        {
            ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
            if (IconButton(WD_ICON_CLOSE, "x", "Clear search"))
            {
                buffer[0] = '\0';
                changed = true;
            }
        }

        ImGui::PopID();
        return changed;
    }

    bool EditorWidgets::IconButton(const char* icon, const char* fallback, const char* tooltip, bool active)
    {
        ImGui::PushID(fallback);
        ImGui::PushStyleColor(ImGuiCol_Button, active ? ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive) : ImVec4(0, 0, 0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, ImGui::GetStyle().FramePadding.y));

        const float height = ImGui::GetFrameHeight();
        const bool icons = EditorIconsLoaded();
        const float width = icons ? height : ImGui::CalcTextSize(fallback).x + 12.0f;
        const bool pressed = ImGui::Button(icons ? icon : fallback, ImVec2(width, height));

        ImGui::PopStyleVar();
        ImGui::PopStyleColor();
        if (tooltip) ImGui::SetItemTooltip("%s", tooltip);
        ImGui::PopID();
        return pressed;
    }

    bool EditorWidgets::SectionHeader(const char* label, ImGuiTreeNodeFlags flags)
    {
        ImGui::PushStyleColor(ImGuiCol_Header, ImGui::GetStyleColorVec4(ImGuiCol_Button));
        const bool open = ImGui::CollapsingHeader(label, flags);
        ImGui::PopStyleColor();
        return open;
    }

    bool EditorWidgets::ContainsText(const char* text, const char* needle)
    {
        if (!needle || !needle[0]) return true;

        for (; *text; ++text)
        {
            size_t i = 0;
            while (needle[i] && text[i] && std::tolower((unsigned char)text[i]) == std::tolower((unsigned char)needle[i]))
                i++;
            if (!needle[i]) return true;
        }
        return false;
    }
} // namespace Wild

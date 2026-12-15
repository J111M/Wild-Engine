#pragma once

#include <glm/glm.hpp>
#include <imgui.h>

#include <cstddef>
#include <memory>

namespace Wild
{
    class Texture;

    namespace EditorWidgets
    {
        bool DragFloat3Colored(const char* name, glm::vec3& value, float speed = 0.1f);

        void TextureImage(Texture* texture, glm::vec2 imageSize = {150.0f, 150.0f});
        void TextureImage(const std::shared_ptr<Texture>& texture, glm::vec2 imageSize = {150.0f, 150.0f});

        // Full width search box with a clear button, returns true when the text changed
        bool SearchField(const char* id, char* buffer, size_t bufferSize, const char* hint);

        // Square toolbar button, falls back to text when the icon font is missing
        bool IconButton(const char* icon, const char* fallback, const char* tooltip, bool active = false);

        // CollapsingHeader in grey, the theme's header colour is the accent of selected rows
        bool SectionHeader(const char* label, ImGuiTreeNodeFlags flags = 0);

        // Case insensitive, an empty needle matches everything
        bool ContainsText(const char* text, const char* needle);
    } // namespace EditorWidgets
} // namespace Wild

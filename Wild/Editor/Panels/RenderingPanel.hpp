#pragma once

#include "Editor/EditorIcons.hpp"
#include "Editor/EditorPanel.hpp"

#include <functional>
#include <string>
#include <vector>

namespace Wild
{
    // All render settings in one searchable place, passes add a section each
    class RenderingPanel final : public EditorPanel
    {
      public:
        const char* Name() const override { return "Rendering"; }
        const char* Icon() const override { return WD_ICON_SLIDERS; }
        void OnRender() override;

        // Replaces the callback when the section already exists, sections are sorted by order
        void SetSection(const std::string& name, int order, std::function<void()> drawSettings);

      private:
        struct Section
        {
            std::string name;
            int order = 0;
            std::function<void()> drawSettings;
        };

        std::vector<Section> m_sections;
        char m_search[128] = {};
    };
} // namespace Wild

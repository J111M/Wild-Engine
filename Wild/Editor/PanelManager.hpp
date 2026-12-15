#pragma once

#include "Editor/EditorPanel.hpp"

#include <memory>
#include <string>
#include <vector>

namespace Wild
{
    class PanelManager
    {
      public:
        EditorPanel* Register(std::unique_ptr<EditorPanel> panel);

        void RenderPanels();
        void RenderWindowMenu();

        EditorPanel* Find(const char* name);

        // Docked tab bar of this panel's node stays hidden, used by the lone centre viewport
        void HideTabBar(const char* name) { m_hiddenTabBars.emplace_back(name); }

        // Back to each panel's defaultOpen state
        void ResetVisibility();

      private:
        std::vector<std::unique_ptr<EditorPanel>> m_panels;
        std::vector<std::string> m_hiddenTabBars;
    };
} // namespace Wild

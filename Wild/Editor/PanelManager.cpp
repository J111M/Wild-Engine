#include "Editor/PanelManager.hpp"

#include "Editor/EditorIcons.hpp"

#include <imgui_internal.h>

#include <algorithm>
#include <cstring>
#include <utility>

namespace Wild
{
    EditorPanel* PanelManager::Register(std::unique_ptr<EditorPanel> panel)
    {
        panel->visible = panel->defaultOpen;
        m_panels.push_back(std::move(panel));
        return m_panels.back().get();
    }

    void PanelManager::ResetVisibility()
    {
        for (auto& panel : m_panels) panel->visible = panel->defaultOpen;
    }

    void PanelManager::RenderPanels()
    {
        const bool icons = EditorIconsLoaded();
        std::string title;

        for (auto& panel : m_panels)
        {
            if (!panel->visible) continue;

            // The ### part keeps the window id equal to the hash of the plain name
            const char* icon = panel->Icon();
            if (icon && icons)
            {
                title = icon;
                title += "  ";
                title += panel->Name();
                title += "###";
                title += panel->Name();
            }
            else
                title = panel->Name();

            if (std::find(m_hiddenTabBars.begin(), m_hiddenTabBars.end(), panel->Name()) != m_hiddenTabBars.end())
            {
                ImGuiWindowClass windowClass;
                windowClass.DockNodeFlagsOverrideSet = ImGuiDockNodeFlags_HiddenTabBar;
                ImGui::SetNextWindowClass(&windowClass);
            }

            if (panel->NoPadding()) ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

            // Taking focus on appearing would override which tab the layout has in front
            const ImGuiWindowFlags flags = panel->WindowFlags() | ImGuiWindowFlags_NoFocusOnAppearing;
            bool open = ImGui::Begin(title.c_str(), &panel->visible, flags);

            if (panel->NoPadding()) ImGui::PopStyleVar();

            if (open) panel->OnRender();
            ImGui::End();
        }
    }

    void PanelManager::RenderWindowMenu()
    {
        std::vector<std::string> categories = {"Core", "Debug"};
        for (auto& panel : m_panels)
        {
            const std::string category = panel->Category();
            if (std::find(categories.begin(), categories.end(), category) == categories.end()) categories.push_back(category);
        }

        for (const auto& category : categories)
        {
            bool hasAny = false;
            for (auto& panel : m_panels)
            {
                if (category != panel->Category()) continue;
                if (!hasAny)
                {
                    ImGui::SeparatorText(category.c_str());
                    hasAny = true;
                }
                ImGui::MenuItem(panel->Name(), nullptr, &panel->visible);
            }
        }
    }

    EditorPanel* PanelManager::Find(const char* name)
    {
        for (auto& panel : m_panels)
        {
            if (std::strcmp(panel->Name(), name) == 0) return panel.get();
        }
        return nullptr;
    }
} // namespace Wild

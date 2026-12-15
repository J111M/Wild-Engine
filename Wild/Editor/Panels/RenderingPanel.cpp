#include "Editor/Panels/RenderingPanel.hpp"

#include "Editor/EditorWidgets.hpp"
#include "Editor/SettingsUI.hpp"

#include <algorithm>

namespace Wild
{
    void RenderingPanel::OnRender()
    {
        EditorWidgets::SearchField("##RenderingSearch", m_search, sizeof(m_search), "Search settings...");
        ImGui::Spacing();

        // The sections scroll, the search box stays put
        ImGui::BeginChild("##RenderingSections", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);

        const bool filtering = SettingsUI::HasFilter(m_search);
        int shown = 0;

        for (const Section& section : m_sections)
        {
            // A name match shows every setting of the section, so it is drawn without a filter
            const bool nameMatches = filtering && SettingsUI::MatchesFilter(m_search, section.name.c_str());
            if (filtering && !nameMatches && SettingsUI::CountMatches(m_search, section.drawSettings, section.name.c_str()) == 0)
                continue;

            shown++;

            ImGui::PushID(section.name.c_str());

            // The filtered view has its own ID so forcing it open leaves the user's open state alone
            ImGui::PushID(filtering ? "filtered" : "normal");
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_None;
            if (filtering) ImGui::SetNextItemOpen(true, ImGuiCond_Always);
            else if (section.name == "Lighting") flags |= ImGuiTreeNodeFlags_DefaultOpen;

            const bool open = EditorWidgets::SectionHeader(section.name.c_str(), flags);
            ImGui::PopID();

            if (open)
            {
                ImGui::Spacing();
                SettingsUI::Draw(nameMatches ? "" : m_search, section.drawSettings, section.name.c_str());
                ImGui::Spacing();
            }

            ImGui::PopID();
        }

        if (filtering && shown == 0)
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("No settings match \"%s\"", m_search);
            ImGui::PopStyleColor();
        }

        ImGui::EndChild();
    }

    void RenderingPanel::SetSection(const std::string& name, int order, std::function<void()> drawSettings)
    {
        auto it = std::find_if(m_sections.begin(), m_sections.end(), [&](const Section& s) { return s.name == name; });

        if (it != m_sections.end())
        {
            if (it->order == order)
            {
                it->drawSettings = std::move(drawSettings);
                return;
            }

            m_sections.erase(it);
        }

        // Inserted after sections of equal order so the order they were added in is kept
        auto position = std::upper_bound(
            m_sections.begin(), m_sections.end(), order, [](int value, const Section& s) { return value < s.order; });
        m_sections.insert(position, Section{name, order, std::move(drawSettings)});
    }
} // namespace Wild

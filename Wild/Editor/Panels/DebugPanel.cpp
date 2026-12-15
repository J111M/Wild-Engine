#include "Editor/Panels/DebugPanel.hpp"

#include <imgui.h>

namespace Wild
{
    void DebugPanel::OnRender()
    {
        ImGui::SeparatorText("Debug Drawing");

        auto& debug = m_state.debug;
        ImGui::Checkbox("Master Debug Draw", &debug.masterDebugDraw);

        ImGui::BeginDisabled(!debug.masterDebugDraw);
        ImGui::Checkbox("Show Colliders", &debug.showColliders);
        ImGui::EndDisabled();

        if (!m_watches.empty())
        {
            ImGui::SeparatorText("Watches");
            for (auto& [name, drawValue] : m_watches)
                drawValue();
        }
    }
} // namespace Wild

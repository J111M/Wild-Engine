#pragma once

#include "Editor/EditorIcons.hpp"
#include "Editor/EditorPanel.hpp"
#include "Editor/EditorState.hpp"

namespace Wild
{
    class InspectorPanel final : public EditorPanel
    {
      public:
        explicit InspectorPanel(EditorState& state) : m_state(state) {}

        const char* Name() const override { return "Properties"; }
        const char* Icon() const override { return WD_ICON_SETTINGS; }
        const char* Category() const override { return "Core"; }
        void OnRender() override;

      private:
        void DrawEmptyState();

        EditorState& m_state;
        char m_search[64]{};
        char m_nameBuffer[256]{};
        bool m_nameActive = false;
    };
} // namespace Wild

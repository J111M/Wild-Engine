#pragma once

#include "Editor/EditorLogSink.hpp"
#include "Editor/EditorIcons.hpp"
#include "Editor/EditorPanel.hpp"

#include <imgui.h>

#include <vector>

namespace Wild
{
    class ConsolePanel final : public EditorPanel
    {
      public:
        const char* Name() const override { return "Output Log"; }
        const char* Icon() const override { return WD_ICON_TERMINAL; }
        const char* Category() const override { return "Core"; }
        void OnRender() override;

      private:
        static constexpr size_t MaxEntries = 8192;

        void DrawToolbar();
        void RebuildVisible();
        void CopyVisible() const;

        std::vector<EditorLogSink::Entry> m_entries;
        std::vector<int> m_visible; // indices into m_entries that pass the filters
        int m_counts[4] = {};       // messages, warnings, errors, debug
        bool m_dirty = true;

        bool m_show[4] = {true, true, true, true};
        ImGuiTextFilter m_filter;
        bool m_autoScroll = true;
        bool m_stickToBottom = true;
        float m_lastScrollY = 0.0f;
    };
} // namespace Wild

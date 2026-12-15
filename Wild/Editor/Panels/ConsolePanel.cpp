#include "Editor/Panels/ConsolePanel.hpp"

#include "Editor/EditorWidgets.hpp"

#include <imgui.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace Wild
{
    namespace
    {
        // 0 = message, 1 = warning, 2 = error, 3 = debug and trace
        int LevelCategory(spdlog::level::level_enum level)
        {
            if (level == spdlog::level::warn) return 1;
            if (level >= spdlog::level::err) return 2;
            if (level <= spdlog::level::debug) return 3;
            return 0;
        }

        ImVec4 LevelColor(spdlog::level::level_enum level)
        {
            switch (level)
            {
            case spdlog::level::trace:
            case spdlog::level::debug:
                return ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled);
            case spdlog::level::warn:
                return ImVec4(0.90f, 0.75f, 0.30f, 1.0f);
            case spdlog::level::err:
                return ImVec4(0.90f, 0.40f, 0.40f, 1.0f);
            case spdlog::level::critical:
                return ImVec4(1.00f, 0.25f, 0.25f, 1.0f);
            default:
                return ImGui::GetStyleColorVec4(ImGuiCol_Text);
            }
        }

        const char* LevelIcon(spdlog::level::level_enum level)
        {
            switch (LevelCategory(level))
            {
            case 1: return WD_ICON_WARNING;
            case 2: return WD_ICON_ERROR;
            default: return WD_ICON_INFO;
            }
        }

        const char* LevelFallback(spdlog::level::level_enum level)
        {
            switch (LevelCategory(level))
            {
            case 1: return "[W]";
            case 2: return "[E]";
            default: return "[I]";
            }
        }

        // Rows have a fixed height, so only the first line of a message is shown
        const char* FirstLineEnd(const std::string& text)
        {
            const size_t newline = text.find_first_of("\r\n");
            return newline == std::string::npos ? text.c_str() + text.size() : text.c_str() + newline;
        }

        std::string FormatLine(const EditorLogSink::Entry& entry)
        {
            return std::string("[") + entry.time + "] " + entry.text;
        }
    } // namespace

    void ConsolePanel::OnRender()
    {
        // Pull whatever the sink collected since last frame (any thread may
        // have logged from here on everything is main-thread only)
        const size_t before = m_entries.size();
        EditorLogSink::Instance()->Drain(m_entries);
        if (m_entries.size() != before) m_dirty = true;

        if (m_entries.size() > MaxEntries)
        {
            m_entries.erase(m_entries.begin(), m_entries.begin() + (m_entries.size() - MaxEntries));
            m_dirty = true;
        }

        DrawToolbar();

        if (m_dirty) RebuildVisible();

        ImGui::Separator();

        if (ImGui::BeginChild("##ConsoleScroll", ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_AlwaysVerticalScrollbar))
        {
            // Track whether the user wants to follow the log: reaching the bottom re-attaches, scrolling up detaches
            const float scrollY = ImGui::GetScrollY();
            if (scrollY >= ImGui::GetScrollMaxY() - 1.0f) m_stickToBottom = true;
            else if (scrollY < m_lastScrollY - 0.5f) m_stickToBottom = false;
            m_lastScrollY = scrollY;

            const ImGuiStyle& style = ImGui::GetStyle();
            const float lineHeight = ImGui::GetTextLineHeight();
            const float rowHeight = lineHeight + style.ItemSpacing.y;
            const bool icons = EditorIconsLoaded();
            const float iconWidth = icons ? ImGui::GetFontSize() * 1.3f : ImGui::CalcTextSize("[W]").x + 6.0f;
            const float timeWidth = ImGui::CalcTextSize("00:00:00").x + 8.0f;

            ImGuiListClipper clipper;
            clipper.Begin((int)m_visible.size(), rowHeight);
            while (clipper.Step())
            {
                for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; i++)
                {
                    const int index = m_visible[(size_t)i];
                    const EditorLogSink::Entry& entry = m_entries[(size_t)index];

                    ImGui::PushID(index);
                    const ImVec2 start = ImGui::GetCursorScreenPos();
                    const float width = ImGui::GetContentRegionAvail().x;

                    ImGui::Selectable("##row", false, 0, ImVec2(0.0f, lineHeight));

                    const char* lineEnd = FirstLineEnd(entry.text);
                    const float textWidth = width - iconWidth - timeWidth - 2.0f;
                    if (ImGui::IsItemHovered() && (*lineEnd != '\0' || ImGui::CalcTextSize(entry.text.c_str(), lineEnd).x > textWidth) &&
                        ImGui::BeginItemTooltip())
                    {
                        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 60.0f);
                        ImGui::TextUnformatted(entry.text.c_str());
                        ImGui::PopTextWrapPos();
                        ImGui::EndTooltip();
                    }

                    ImDrawList* drawList = ImGui::GetWindowDrawList();
                    const ImU32 color = ImGui::GetColorU32(LevelColor(entry.level));
                    float x = start.x + 2.0f;

                    drawList->AddText(ImVec2(x, start.y), color, icons ? LevelIcon(entry.level) : LevelFallback(entry.level));
                    x += iconWidth;
                    drawList->AddText(ImVec2(x, start.y), ImGui::GetColorU32(ImGuiCol_TextDisabled), entry.time);
                    x += timeWidth;

                    drawList->PushClipRect(ImVec2(x, start.y), ImVec2(start.x + width, start.y + lineHeight), true);
                    drawList->AddText(ImVec2(x, start.y), color, entry.text.c_str(), lineEnd);
                    drawList->PopClipRect();

                    if (ImGui::BeginPopupContextItem("##RowMenu"))
                    {
                        if (ImGui::MenuItem("Copy line")) ImGui::SetClipboardText(FormatLine(entry).c_str());
                        if (ImGui::MenuItem("Copy all visible")) CopyVisible();
                        ImGui::EndPopup();
                    }
                    ImGui::PopID();
                }
            }

            if (ImGui::BeginPopupContextWindow("##LogMenu", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
            {
                if (ImGui::MenuItem("Copy all visible")) CopyVisible();
                if (ImGui::MenuItem("Clear"))
                {
                    m_entries.clear();
                    m_dirty = true;
                }
                ImGui::EndPopup();
            }

            if (m_autoScroll && m_stickToBottom) ImGui::SetScrollHereY(1.0f);
        }
        ImGui::EndChild();
    }

    void ConsolePanel::DrawToolbar()
    {
        struct Toggle
        {
            const char* icon;
            const char* label;
            ImVec4 color;
        };

        const Toggle toggles[4] = {
            {WD_ICON_INFO, "Messages", ImGui::GetStyleColorVec4(ImGuiCol_Text)},
            {WD_ICON_WARNING, "Warnings", ImVec4(0.90f, 0.75f, 0.30f, 1.0f)},
            {WD_ICON_ERROR, "Errors", ImVec4(0.90f, 0.40f, 0.40f, 1.0f)},
            {WD_ICON_BUG, "Debug", ImGui::GetStyleColorVec4(ImGuiCol_Text)},
        };

        const bool icons = EditorIconsLoaded();
        bool changed = false;

        for (int i = 0; i < 4; i++)
        {
            char label[64];
            if (icons) std::snprintf(label, sizeof(label), "%s %s %d###toggle%d", toggles[i].icon, toggles[i].label, m_counts[i], i);
            else std::snprintf(label, sizeof(label), "%s %d###toggle%d", toggles[i].label, m_counts[i], i);

            ImGui::PushStyleColor(ImGuiCol_Button, m_show[i] ? ImGui::GetStyleColorVec4(ImGuiCol_Border) : ImVec4(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_Text, m_show[i] ? toggles[i].color : ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            if (ImGui::Button(label))
            {
                m_show[i] = !m_show[i];
                changed = true;
            }
            ImGui::PopStyleColor(2);
            ImGui::SameLine(0.0f, 4.0f);
        }

        if (EditorWidgets::IconButton(WD_ICON_CLEAR, "Clear", "Clear the log"))
        {
            m_entries.clear();
            changed = true;
        }
        ImGui::SameLine(0.0f, 2.0f);

        if (EditorWidgets::IconButton(WD_ICON_SCROLL_DOWN, "Auto", "Auto-scroll", m_autoScroll))
        {
            m_autoScroll = !m_autoScroll;
            if (m_autoScroll) m_stickToBottom = true;
        }
        ImGui::SameLine(0.0f, 2.0f);

        // Right aligned filter
        const float filterWidth = 220.0f;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - filterWidth));
        if (EditorWidgets::SearchField("##LogFilter", m_filter.InputBuf, sizeof(m_filter.InputBuf), "Filter (-exclude)"))
        {
            m_filter.Build();
            changed = true;
        }

        if (changed) m_dirty = true;
    }

    void ConsolePanel::RebuildVisible()
    {
        m_dirty = false;
        m_visible.clear();
        std::fill(std::begin(m_counts), std::end(m_counts), 0);

        for (size_t i = 0; i < m_entries.size(); i++)
        {
            const EditorLogSink::Entry& entry = m_entries[i];
            const int category = LevelCategory(entry.level);
            m_counts[category]++;

            if (!m_show[category]) continue;
            if (!m_filter.PassFilter(entry.text.c_str())) continue;
            m_visible.push_back((int)i);
        }
    }

    void ConsolePanel::CopyVisible() const
    {
        std::string all;
        for (int index : m_visible)
        {
            all += FormatLine(m_entries[(size_t)index]);
            all += '\n';
        }
        ImGui::SetClipboardText(all.c_str());
    }
} // namespace Wild

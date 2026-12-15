#include "Editor/SettingsUI.hpp"

#include "Editor/EditorWidgets.hpp"

#include <imgui_internal.h>

#include <cfloat>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

namespace Wild::SettingsUI
{
    namespace
    {
        constexpr float LABEL_FRACTION = 0.42f;

        enum class Mode
        {
            Drawing,
            Counting
        };

        struct GroupInfo
        {
            int rows = 0;
            bool titleMatched = false;
            size_t nestedGroups = 0;
        };

        struct Context
        {
            Mode mode = Mode::Drawing;
            std::vector<std::string> words;

            // Section name followed by the titles of the open groups, searched together with each label
            std::string prefix;
            std::vector<size_t> prefixSizes;

            // Groups are identified by the order they are begun in, so the counting pass can describe the drawing pass
            std::vector<GroupInfo> infos;
            std::vector<size_t> openGroups;
            size_t groupSeq = 0;
            int matches = 0;

            std::string cachedFilter;
            std::string cachedSection;
            bool cacheValid = false;
        };

        Context g;

        std::vector<std::string> SplitWords(const char* text)
        {
            std::vector<std::string> words;
            if (!text) return words;

            std::string current;
            for (const char* c = text;; ++c)
            {
                if (*c == '\0' || *c == ' ' || *c == '\t')
                {
                    if (!current.empty()) words.push_back(std::move(current));
                    current.clear();
                    if (*c == '\0') break;
                }
                else
                {
                    current += *c;
                }
            }
            return words;
        }

        bool WordsMatch(const std::vector<std::string>& words, const std::string& text)
        {
            for (const auto& word : words)
                if (!EditorWidgets::ContainsText(text.c_str(), word.c_str())) return false;
            return true;
        }

        void BeginContext(Mode mode, const char* filter, const char* sectionName)
        {
            g.mode = mode;
            g.words = SplitWords(filter);
            g.prefix = sectionName ? sectionName : "";
            g.prefixSizes.clear();
            g.openGroups.clear();
            g.groupSeq = 0;
            g.matches = 0;
        }

        void EndContext()
        {
            g.mode = Mode::Drawing;
            g.words.clear();
            g.prefix.clear();
            g.prefixSizes.clear();
            g.openGroups.clear();
        }

        void RunCounting(const char* filter, const std::function<void()>& drawSettings, const char* sectionName)
        {
            g.infos.clear();
            BeginContext(Mode::Counting, filter, sectionName);
            if (drawSettings) drawSettings();
        }

        // Counts the row while counting, otherwise says whether it should be drawn
        bool RowShown(const char* label)
        {
            const bool match = g.words.empty() || WordsMatch(g.words, g.prefix + " " + label);

            if (g.mode == Mode::Counting)
            {
                if (match)
                {
                    g.matches++;
                    for (const size_t group : g.openGroups)
                        g.infos[group].rows++;
                }
                return false;
            }
            return match;
        }

        void PushGroupTitle(const char* title)
        {
            g.prefixSizes.push_back(g.prefix.size());
            g.prefix += " ";
            g.prefix += title;
        }

        void PopGroupTitle()
        {
            g.prefix.resize(g.prefixSizes.back());
            g.prefixSizes.pop_back();
        }

        // The label cell is a fixed fraction of the width, longer labels get an ellipsis and a tooltip
        void DrawLabel(const char* label)
        {
            const ImGuiStyle& style = ImGui::GetStyle();
            const float cellWidth = std::floor(ImGui::GetContentRegionAvail().x * LABEL_FRACTION);
            const float textWidth = ImMax(cellWidth - style.ItemSpacing.x, 1.0f);

            const ImVec2 pos = ImGui::GetCursorScreenPos();
            const ImVec2 textSize = ImGui::CalcTextSize(label);
            const ImVec2 textPos(pos.x, pos.y + style.FramePadding.y);

            ImGui::Dummy(ImVec2(cellWidth, ImGui::GetFrameHeight()));

            ImDrawList* drawList = ImGui::GetWindowDrawList();
            if (textSize.x > textWidth)
            {
                ImGui::RenderTextEllipsis(drawList,
                                          textPos,
                                          ImVec2(pos.x + textWidth, textPos.y + textSize.y),
                                          pos.x + textWidth,
                                          label,
                                          nullptr,
                                          &textSize);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled | ImGuiHoveredFlags_ForTooltip))
                    ImGui::SetTooltip("%s", label);
            }
            else
            {
                drawList->AddText(textPos, ImGui::GetColorU32(ImGuiCol_Text), label);
            }

            ImGui::SameLine(0.0f, 0.0f);
        }

        template <typename Control> bool Row(const char* label, Control&& control)
        {
            if (!RowShown(label)) return false;

            ImGui::PushID(label);
            DrawLabel(label);
            ImGui::SetNextItemWidth(-FLT_MIN);
            const bool changed = control();
            ImGui::PopID();
            return changed;
        }
    } // namespace

    bool HasFilter(const char* filter) { return !SplitWords(filter).empty(); }

    bool MatchesFilter(const char* filter, const char* text) { return WordsMatch(SplitWords(filter), text ? text : ""); }

    int CountMatches(const char* filter, const std::function<void()>& drawSettings, const char* sectionName)
    {
        RunCounting(filter, drawSettings, sectionName);
        const int matches = g.matches;
        EndContext();

        // Draw runs right after with the same filter, so it can reuse the group results
        g.cachedFilter = filter ? filter : "";
        g.cachedSection = sectionName ? sectionName : "";
        g.cacheValid = true;
        return matches;
    }

    void Draw(const char* filter, const std::function<void()>& drawSettings, const char* sectionName)
    {
        const std::string filterText = filter ? filter : "";
        const std::string sectionText = sectionName ? sectionName : "";

        if (HasFilter(filter))
        {
            if (!(g.cacheValid && g.cachedFilter == filterText && g.cachedSection == sectionText))
            {
                RunCounting(filter, drawSettings, sectionName);
                EndContext();
            }
        }
        else
        {
            g.infos.clear();
        }
        g.cacheValid = false;

        BeginContext(Mode::Drawing, filter, sectionName);
        if (drawSettings) drawSettings();
        EndContext();
    }

    bool Checkbox(const char* label, bool* value)
    {
        return Row(label, [&] { return ImGui::Checkbox("##v", value); });
    }

    bool SliderFloat(const char* label, float* value, float min, float max, const char* format, ImGuiSliderFlags flags)
    {
        return Row(label, [&] { return ImGui::SliderFloat("##v", value, min, max, format, flags); });
    }

    bool SliderFloat2(const char* label, float* values, float min, float max, const char* format)
    {
        return Row(label, [&] { return ImGui::SliderFloat2("##v", values, min, max, format); });
    }

    bool SliderFloat3(const char* label, float* values, float min, float max, const char* format)
    {
        return Row(label, [&] { return ImGui::SliderFloat3("##v", values, min, max, format); });
    }

    bool SliderInt(const char* label, int* value, int min, int max, const char* format)
    {
        return Row(label, [&] { return ImGui::SliderInt("##v", value, min, max, format); });
    }

    bool ColorEdit3(const char* label, float* color)
    {
        return Row(label, [&] { return ImGui::ColorEdit3("##v", color); });
    }

    bool ColorEdit4(const char* label, float* color)
    {
        return Row(label, [&] { return ImGui::ColorEdit4("##v", color); });
    }

    bool Combo(const char* label, int* current, const char* const items[], int count)
    {
        return Row(label, [&] { return ImGui::Combo("##v", current, items, count); });
    }

    bool Button(const char* label)
    {
        if (!RowShown(label)) return false;

        ImGui::PushID(label);
        const bool pressed = ImGui::Button(label, ImVec2(-FLT_MIN, 0.0f));
        ImGui::PopID();
        return pressed;
    }

    void Value(const char* label, const char* format, ...)
    {
        if (!RowShown(label)) return;

        char text[512];
        va_list args;
        va_start(args, format);
        vsnprintf(text, sizeof(text), format, args);
        va_end(args);

        ImGui::PushID(label);
        DrawLabel(label);
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(text);
        ImGui::PopID();
    }

    void Note(const char* format, ...)
    {
        if (g.mode == Mode::Counting || !g.words.empty()) return;

        va_list args;
        va_start(args, format);
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrappedV(format, args);
        ImGui::PopStyleColor();
        va_end(args);
    }

    bool BeginGroup(const char* title, bool defaultOpen)
    {
        const size_t index = g.groupSeq++;

        if (g.mode == Mode::Counting)
        {
            if (g.infos.size() <= index) g.infos.resize(index + 1);
            g.infos[index] = GroupInfo{};
            g.infos[index].titleMatched = !g.words.empty() && WordsMatch(g.words, g.prefix + " " + title);

            g.openGroups.push_back(index);
            PushGroupTitle(title);
            return true;
        }

        const bool filtering = !g.words.empty();
        if (filtering)
        {
            const GroupInfo info = index < g.infos.size() ? g.infos[index] : GroupInfo{1, true, 0};
            if (info.rows == 0 && !info.titleMatched)
            {
                // The groups inside are never begun, so step over them to keep the order in sync
                g.groupSeq += info.nestedGroups;
                return false;
            }
        }

        // The filtered view has its own ID so forcing it open leaves the user's collapsed state alone
        ImGui::PushID(filtering ? "filtered" : "normal");
        if (filtering) ImGui::SetNextItemOpen(true, ImGuiCond_Always);

        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth;
        if (defaultOpen) flags |= ImGuiTreeNodeFlags_DefaultOpen;

        const bool open = ImGui::TreeNodeEx(title, flags);
        if (!open)
        {
            ImGui::PopID();
            return false;
        }

        g.openGroups.push_back(index);
        PushGroupTitle(title);
        return true;
    }

    void EndGroup()
    {
        if (g.openGroups.empty()) return;

        const size_t index = g.openGroups.back();
        if (g.mode == Mode::Counting) g.infos[index].nestedGroups = g.groupSeq - index - 1;

        g.openGroups.pop_back();
        PopGroupTitle();

        if (g.mode == Mode::Drawing)
        {
            ImGui::TreePop();
            ImGui::PopID();
        }
    }

    void BeginDisabled(bool disabled)
    {
        if (g.mode == Mode::Drawing) ImGui::BeginDisabled(disabled);
    }

    void EndDisabled()
    {
        if (g.mode == Mode::Drawing) ImGui::EndDisabled();
    }
} // namespace Wild::SettingsUI

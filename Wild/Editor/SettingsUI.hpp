#pragma once

#include <imgui.h>

#include <functional>

namespace Wild
{
    // Widgets for the Rendering tab. Each one is a label / control row that hides itself when it doesn't match the search,
    // so render settings must go through these instead of calling ImGui directly
    namespace SettingsUI
    {
        // Used by the Rendering panel around a section's callback. CountMatches draws nothing and always reports "unchanged"
        // The filter is split into words that must all be found in "section + group titles + label"
        int CountMatches(const char* filter, const std::function<void()>& drawSettings, const char* sectionName = "");
        void Draw(const char* filter, const std::function<void()>& drawSettings, const char* sectionName = "");

        // True when the filter has at least one word
        bool HasFilter(const char* filter);

        // True when every word of the filter is found in the text, case insensitive
        bool MatchesFilter(const char* filter, const char* text);

        bool Checkbox(const char* label, bool* value);
        bool SliderFloat(const char* label, float* value, float min, float max, const char* format = "%.3f",
                         ImGuiSliderFlags flags = 0);
        bool SliderFloat2(const char* label, float* values, float min, float max, const char* format = "%.3f");
        bool SliderFloat3(const char* label, float* values, float min, float max, const char* format = "%.3f");
        bool SliderInt(const char* label, int* value, int min, int max, const char* format = "%d");
        bool ColorEdit3(const char* label, float* color);
        bool ColorEdit4(const char* label, float* color);
        bool Combo(const char* label, int* current, const char* const items[], int count);
        bool Button(const char* label);

        // Read-only row, formatted like printf
        void Value(const char* label, const char* format, ...) IM_FMTARGS(2);

        // Read-only note, only shown when there is no search
        void Note(const char* format, ...) IM_FMTARGS(1);

        // Collapsible sub group. A search that matches the title shows everything inside, always call EndGroup when it returns true
        bool BeginGroup(const char* title, bool defaultOpen = true);
        void EndGroup();

        void BeginDisabled(bool disabled);
        void EndDisabled();
    } // namespace SettingsUI
} // namespace Wild

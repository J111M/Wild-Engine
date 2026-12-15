#include "Editor/Panels/FrameResourcesPanel.hpp"

#include "Core/Engine.hpp"
#include "Editor/EditorWidgets.hpp"
#include "Renderer/Renderer.hpp"
#include "Renderer/TexturePreview.hpp"

#include <imgui.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>

namespace Wild
{
    namespace
    {
        constexpr float CELL_WIDTH = 144.0f;
        constexpr float CELL_IMAGE_HEIGHT = 81.0f;
        constexpr float CELL_PADDING = 4.0f;
        constexpr float DETAILS_WIDTH = 260.0f;
        constexpr float LABEL_WIDTH = 72.0f;

        const char* FACE_NAMES[6] = {"+X", "-X", "+Y", "-Y", "+Z", "-Z"};

        ImTextureID TextureIdOf(Texture* texture) { return (ImTextureID)texture->GetSrv()->GetGpuHandle().ptr; }

        // "1920x1080 RGBA16F", arrays add their layer count, volumes their depth
        std::string SizeText(const PreviewSource& source)
        {
            const TextureDesc& desc = source.desc;
            char text[96];
            if (source.IsVolume())
                std::snprintf(text, sizeof(text), "%ux%ux%u", desc.width, desc.height, desc.depthOrArray);
            else if (source.IsArray())
                std::snprintf(text, sizeof(text), "%ux%u [%u]", desc.width, desc.height, desc.depthOrArray);
            else if (source.IsCube())
                std::snprintf(text, sizeof(text), "%ux%u cube", desc.width, desc.height);
            else
                std::snprintf(text, sizeof(text), "%ux%u", desc.width, desc.height);

            return std::string(text) + " " + TexturePreview::FormatName(desc.format, source.IsDepth());
        }

        const char* TypeName(const PreviewSource& source)
        {
            if (source.IsDepth()) return "Depth";
            if (source.IsCube()) return "Cubemap";
            if (source.IsVolume()) return "3D";
            if (source.IsArray()) return "2D array";
            return "2D";
        }

        bool SegmentButton(const char* label, bool active)
        {
            if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_ButtonActive));
            const bool pressed = ImGui::Button(label);
            if (active) ImGui::PopStyleColor();
            return pressed;
        }

        void RowLabel(const char* label)
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(label);
            ImGui::SameLine(LABEL_WIDTH);
            ImGui::SetNextItemWidth(-FLT_MIN);
        }

        bool Matches(const PreviewSource& source, const char* search)
        {
            return EditorWidgets::ContainsText(source.name.c_str(), search) ||
                   EditorWidgets::ContainsText(source.key.c_str(), search) ||
                   EditorWidgets::ContainsText(TexturePreview::FormatName(source.desc.format, source.IsDepth()), search);
        }
    } // namespace

    void FrameResourcesPanel::OnRender()
    {
        auto renderer = engine.GetRenderer();
        if (!renderer) return;

        TexturePreview& preview = renderer->GetTexturePreview();

        if (!m_hooked)
        {
            std::weak_ptr<bool> alive = m_alive;
            preview.SetUpdateCallback([this, alive]() {
                if (!alive.expired()) SyncViewport();
            });
            m_hooked = true;
        }

        m_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

        DrawToolbar(preview);

        const float detailsWidth = std::min(DETAILS_WIDTH, ImGui::GetContentRegionAvail().x * 0.5f);
        const float gridWidth = ImGui::GetContentRegionAvail().x - detailsWidth - ImGui::GetStyle().ItemSpacing.x;

        if (ImGui::BeginChild("##FrameGrid", ImVec2(gridWidth, 0.0f), ImGuiChildFlags_None)) DrawGrid(preview);
        ImGui::EndChild();

        ImGui::SameLine();

        if (ImGui::BeginChild("##FrameDetails", ImVec2(0.0f, 0.0f), ImGuiChildFlags_Borders)) DrawDetails(preview);
        ImGui::EndChild();
    }

    void FrameResourcesPanel::SyncViewport()
    {
        auto renderer = engine.GetRenderer();
        if (!renderer) return;

        TexturePreview& preview = renderer->GetTexturePreview();

        if (!preview.GetSelection().empty())
        {
            // The viewport asked to close, or cleared the preview itself
            const bool closed = m_state.closePreview || (m_published != ImTextureID{} && !m_state.preview.IsActive());
            const bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::GetIO().WantTextInput &&
                                (m_focused || m_state.viewportHovered);
            if (!visible || closed || escape) preview.ClearSelection();
        }

        m_state.closePreview = false;
        m_focused = false;

        const std::string& key = preview.GetSelection();
        const PreviewSource* source = key.empty() ? nullptr : preview.FindSource(key);
        Texture* view = preview.GetSelectionView();

        if (!source || !view)
        {
            ClearViewport();
            return;
        }

        const PreviewSettings& settings = preview.GetSettings(*source);

        std::string label = source->name + "  " + SizeText(*source);
        if (settings.mip > 0) label += "  mip " + std::to_string(settings.mip);
        if (source->IsArray() || source->IsVolume()) label += "  slice " + std::to_string(settings.slice);
        if (source->IsCube() && settings.cubeLayout == PreviewCubeLayout::Face)
            label += std::string("  face ") + FACE_NAMES[std::min(settings.slice, 5u)];

        m_state.preview.texture = TextureIdOf(view);
        m_state.preview.size = ImVec2(static_cast<float>(view->Width()), static_cast<float>(view->Height()));
        m_state.preview.label = std::move(label);
        m_published = m_state.preview.texture;
    }

    void FrameResourcesPanel::ClearViewport()
    {
        if (m_published == ImTextureID{}) return;

        m_state.preview = ViewportPreview{};
        m_published = ImTextureID{};
    }

    void FrameResourcesPanel::DrawToolbar(TexturePreview& preview)
    {
        size_t graphCount = 0;
        size_t persistentCount = 0;
        for (const PreviewSource& source : preview.GetSources())
            (source.persistent ? persistentCount : graphCount)++;

        const std::string graphLabel = "Render graph (" + std::to_string(graphCount) + ")";
        const std::string persistentLabel = "Persistent (" + std::to_string(persistentCount) + ")";

        if (SegmentButton("All", m_group == Group::All)) m_group = Group::All;
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        if (SegmentButton(graphLabel.c_str(), m_group == Group::RenderGraph)) m_group = Group::RenderGraph;
        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        if (SegmentButton(persistentLabel.c_str(), m_group == Group::Persistent)) m_group = Group::Persistent;
        ImGui::SameLine();

        EditorWidgets::SearchField("##FrameSearch", m_search, sizeof(m_search), "Search textures");
    }

    void FrameResourcesPanel::DrawGrid(TexturePreview& preview)
    {
        std::vector<const PreviewSource*> graph;
        std::vector<const PreviewSource*> persistent;

        for (const PreviewSource& source : preview.GetSources())
        {
            if (!Matches(source, m_search)) continue;
            if (source.persistent && m_group != Group::RenderGraph) persistent.push_back(&source);
            if (!source.persistent && m_group != Group::Persistent) graph.push_back(&source);
        }

        if (graph.empty() && persistent.empty())
        {
            ImGui::TextDisabled("%s", m_search[0] ? "No textures match the search" : "No textures yet");
            return;
        }

        const bool headers = m_group == Group::All && !graph.empty() && !persistent.empty();

        if (!graph.empty())
        {
            if (headers) ImGui::SeparatorText("Render graph");
            DrawCells(preview, graph);
        }

        if (!persistent.empty())
        {
            if (headers) ImGui::SeparatorText("Persistent");
            DrawCells(preview, persistent);
        }
    }

    void FrameResourcesPanel::DrawCells(TexturePreview& preview, const std::vector<const PreviewSource*>& sources)
    {
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const int columns = std::max(1, static_cast<int>((ImGui::GetContentRegionAvail().x + spacing) / (CELL_WIDTH + spacing)));

        for (size_t i = 0; i < sources.size(); i++)
        {
            if (i % columns != 0) ImGui::SameLine();
            DrawCell(preview, *sources[i]);
        }
    }

    void FrameResourcesPanel::DrawCell(TexturePreview& preview, const PreviewSource& source)
    {
        const float lineHeight = ImGui::GetTextLineHeight();
        const ImVec2 size(CELL_WIDTH, CELL_PADDING * 3.0f + CELL_IMAGE_HEIGHT + lineHeight * 2.0f);

        ImGui::PushID(source.key.c_str());

        const ImVec2 min = ImGui::GetCursorScreenPos();
        const ImVec2 max(min.x + size.x, min.y + size.y);
        const bool clicked = ImGui::InvisibleButton("##Cell", size);
        const bool hovered = ImGui::IsItemHovered();
        const bool selected = preview.GetSelection() == source.key;

        // Only cells on screen ask for a thumbnail, it is rendered next frame
        if (ImGui::IsItemVisible() && !source.unsupported) preview.RequestThumbnail(source.key);

        const ImGuiStyle& style = ImGui::GetStyle();
        ImDrawList* drawList = ImGui::GetWindowDrawList();

        drawList->AddRectFilled(min, max, ImGui::GetColorU32(hovered ? ImGuiCol_FrameBgHovered : ImGuiCol_FrameBg), style.FrameRounding);
        if (selected) drawList->AddRect(min, max, ImGui::GetColorU32(ImGuiCol_ButtonActive), style.FrameRounding, 0, 2.0f);

        const ImVec2 boxMin(min.x + CELL_PADDING, min.y + CELL_PADDING);
        const ImVec2 boxMax(max.x - CELL_PADDING, boxMin.y + CELL_IMAGE_HEIGHT);
        drawList->AddRectFilled(boxMin, boxMax, ImGui::GetColorU32(ImGuiCol_WindowBg));

        Texture* thumbnail = source.unsupported ? nullptr : preview.GetThumbnail(source.key);
        if (thumbnail)
        {
            // Fit the thumbnail in the box at its own aspect
            const float boxWidth = boxMax.x - boxMin.x;
            const float boxHeight = boxMax.y - boxMin.y;
            const float aspect = static_cast<float>(thumbnail->Width()) / static_cast<float>(std::max(thumbnail->Height(), 1u));
            float width = boxWidth;
            float height = width / aspect;
            if (height > boxHeight)
            {
                height = boxHeight;
                width = height * aspect;
            }

            const ImVec2 imageMin(boxMin.x + (boxWidth - width) * 0.5f, boxMin.y + (boxHeight - height) * 0.5f);
            drawList->AddImage(TextureIdOf(thumbnail), imageMin, ImVec2(imageMin.x + width, imageMin.y + height));
        }
        else
        {
            const char* text = source.unsupported ? source.unsupported : "...";
            const ImVec2 textSize = ImGui::CalcTextSize(text);
            const ImVec2 textPos(std::max(boxMin.x + 2.0f, (boxMin.x + boxMax.x - textSize.x) * 0.5f),
                                 (boxMin.y + boxMax.y - textSize.y) * 0.5f);
            const ImVec4 clip(boxMin.x, boxMin.y, boxMax.x, boxMax.y);
            drawList->AddText(ImGui::GetFont(), ImGui::GetFontSize(), textPos, ImGui::GetColorU32(ImGuiCol_TextDisabled), text,
                              nullptr, 0.0f, &clip);
        }

        const ImVec4 textClip(boxMin.x, boxMax.y, boxMax.x, max.y);
        const ImVec2 namePos(boxMin.x, boxMax.y + CELL_PADDING);
        const std::string sizeText = SizeText(source);
        drawList->AddText(ImGui::GetFont(), ImGui::GetFontSize(), namePos, ImGui::GetColorU32(ImGuiCol_Text), source.name.c_str(),
                          nullptr, 0.0f, &textClip);
        drawList->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(namePos.x, namePos.y + lineHeight),
                          ImGui::GetColorU32(ImGuiCol_TextDisabled), sizeText.c_str(), nullptr, 0.0f, &textClip);

        if (ImGui::BeginItemTooltip())
        {
            ImGui::TextUnformatted(source.name.c_str());
            ImGui::TextDisabled("%s  %s, %u mip%s", TypeName(source), sizeText.c_str(), source.desc.mips, source.desc.mips == 1 ? "" : "s");
            ImGui::TextDisabled("Key: %s", source.key.substr(source.key.find(':') + 1).c_str());
            if (source.unsupported) ImGui::TextDisabled("%s, can't be previewed", source.unsupported);
            ImGui::EndTooltip();
        }

        if (clicked && !source.unsupported)
        {
            if (selected)
            {
                preview.ClearSelection();
                ClearViewport();
            }
            else
            {
                // Shown in the viewport once the next frame rendered it
                preview.Select(source.key);
            }
        }

        ImGui::PopID();
    }

    void FrameResourcesPanel::DrawDetails(TexturePreview& preview)
    {
        const std::string& key = preview.GetSelection();
        const PreviewSource* source = key.empty() ? nullptr : preview.FindSource(key);

        if (!source)
        {
            ImGui::TextWrapped("Click a texture to show it in the viewport.");
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("Click it again or press Escape to return to the scene.");
            ImGui::PopStyleColor();
            return;
        }

        const TextureDesc& desc = source->desc;
        PreviewSettings& settings = preview.GetSettings(*source);

        ImGui::TextUnformatted(source->name.c_str());
        ImGui::TextDisabled("%s  %s", TypeName(*source), SizeText(*source).c_str());
        ImGui::Separator();

        if (source->IsDepth())
        {
            int mode = static_cast<int>(settings.depthMode);
            RowLabel("Depth");
            if (ImGui::Combo("##DepthMode", &mode, "Raw\0Linear (m)\0Log\0"))
            {
                settings.depthMode = static_cast<PreviewDepthMode>(mode);
                preview.ResetRange(*source, settings);
            }
        }
        else
        {
            const uint32_t channels = TexturePreview::ChannelCount(desc.format);
            if (channels > 1)
            {
                RowLabel("Channel");
                const char* names[5] = {channels == 2 ? "RG" : "RGB", "R", "G", "B", "A"};
                const uint32_t shown = channels >= 4 ? 5 : channels + 1;
                for (uint32_t i = 0; i < shown; i++)
                {
                    if (i > 0) ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
                    if (SegmentButton(names[i], static_cast<uint32_t>(settings.channel) == i))
                        settings.channel = static_cast<PreviewChannel>(i);
                }
            }
        }

        if (source->IsCube())
        {
            RowLabel("Layout");
            const char* layouts[3] = {"Cross", "Lat-long", "Face"};
            for (int i = 0; i < 3; i++)
            {
                if (i > 0) ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
                if (SegmentButton(layouts[i], static_cast<int>(settings.cubeLayout) == i))
                    settings.cubeLayout = static_cast<PreviewCubeLayout>(i);
            }

            if (settings.cubeLayout == PreviewCubeLayout::Face)
            {
                int face = static_cast<int>(std::min(settings.slice, 5u));
                RowLabel("Face");
                if (ImGui::Combo("##Face", &face, FACE_NAMES, 6)) settings.slice = static_cast<uint32_t>(face);
            }
        }

        if (desc.mips > 1)
        {
            int mip = static_cast<int>(std::min(settings.mip, desc.mips - 1));
            char format[48];
            std::snprintf(format, sizeof(format), "%%d  (%ux%u)", std::max(1u, desc.width >> mip), std::max(1u, desc.height >> mip));
            RowLabel("Mip");
            if (ImGui::SliderInt("##Mip", &mip, 0, static_cast<int>(desc.mips) - 1, format, ImGuiSliderFlags_AlwaysClamp))
                settings.mip = static_cast<uint32_t>(mip);
        }

        if (source->IsArray() || source->IsVolume())
        {
            const uint32_t mip = std::min(settings.mip, std::max(desc.mips, 1u) - 1);
            const uint32_t slices = source->IsVolume() ? std::max(1u, desc.depthOrArray >> mip) : desc.depthOrArray;
            int slice = static_cast<int>(std::min(settings.slice, slices - 1));
            RowLabel(source->IsVolume() ? "Z slice" : "Slice");
            if (ImGui::SliderInt("##Slice", &slice, 0, static_cast<int>(slices) - 1, "%d", ImGuiSliderFlags_AlwaysClamp))
                settings.slice = static_cast<uint32_t>(slice);
        }

        {
            const float speed = std::max(std::abs(settings.rangeMax - settings.rangeMin) * 0.005f, 1e-4f);
            RowLabel("Range");
            ImGui::DragFloatRange2("##Range", &settings.rangeMin, &settings.rangeMax, speed, 0.0f, 0.0f, "%.4g", "%.4g");
        }

        RowLabel("Exposure");
        ImGui::SliderFloat("##Exposure", &settings.exposure, -10.0f, 10.0f, "%+.1f EV");

        if (!source->IsDepth())
        {
            ImGui::SetCursorPosX(LABEL_WIDTH);
            ImGui::Checkbox("sRGB gamma", &settings.gamma);
        }

        const bool measuring = preview.IsAutoRangePending(key);
        ImGui::BeginDisabled(measuring);
        if (ImGui::Button(measuring ? "Measuring..." : "Auto range")) preview.RequestAutoRange(key);
        ImGui::EndDisabled();
        ImGui::SetItemTooltip("Fit the range to the smallest and largest shown value");

        ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
        if (ImGui::Button("Reset")) preview.ResetSettings(*source);
    }
} // namespace Wild

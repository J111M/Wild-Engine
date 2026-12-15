#pragma once

#include "Renderer/PerFrame.hpp"
#include "Renderer/Resources/Texture.hpp"

#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Wild
{
    class CommandList;
    class GPUBuffer;
    class Renderer;
    class TransientResourceCache;

    enum class PreviewChannel : uint32_t
    {
        RGB,
        R,
        G,
        B,
        A
    };

    enum class PreviewDepthMode : uint32_t
    {
        Raw,
        Linear, // Distance in world units
        Log     // Log distance from the near plane to the shadow distance
    };

    enum class PreviewCubeLayout : uint32_t
    {
        Cross,
        LatLong,
        Face
    };

    struct PreviewSettings
    {
        PreviewChannel channel = PreviewChannel::RGB;
        float rangeMin = 0.0f;
        float rangeMax = 1.0f;
        float exposure = 0.0f; // EV, applied after the range
        uint32_t mip = 0;
        uint32_t slice = 0; // Array layer, cube face or volume depth slice
        PreviewDepthMode depthMode = PreviewDepthMode::Log;
        PreviewCubeLayout cubeLayout = PreviewCubeLayout::Cross;
        bool gamma = false;
    };

    // A texture the editor can inspect, found again every frame
    struct PreviewSource
    {
        std::string key; // Stable identity, render graph keys are prefixed so they never clash with persistent ones
        std::string name;
        bool persistent = false;
        TextureDesc desc;
        const char* unsupported = nullptr; // Why it can't be shown, null when it can

        bool IsDepth() const { return (desc.flag & TextureDesc::depthStencil) != 0; }
        bool IsCube() const { return desc.type == TextureType::CUBEMAP; }
        bool IsVolume() const { return desc.type == TextureType::TEXTURE_3D; }
        bool IsArray() const { return desc.type == TextureType::TEXTURE_2D && desc.depthOrArray > 1 && !IsDepth(); }
    };

    // Renders render graph textures into plain RGBA8 2D textures that ImGui can draw
    class TexturePreview
    {
      public:
        TexturePreview();
        ~TexturePreview();

        // Records the requested previews after the graph executed, restoring every source state afterwards
        void Render(CommandList& list, Renderer& renderer, TransientResourceCache& cache);

        // Sources found by the last Render, render graph textures first
        const std::vector<PreviewSource>& GetSources() const { return m_sources; }
        const PreviewSource* FindSource(const std::string& key) const;

        PreviewSettings& GetSettings(const PreviewSource& source);
        void ResetSettings(const PreviewSource& source);
        void ResetRange(const PreviewSource& source, PreviewSettings& settings) const;

        // Consumed by the next Render, so only cells that were visible last frame cost anything
        void RequestThumbnail(const std::string& key) { m_thumbnailRequests.push_back(key); }
        Texture* GetThumbnail(const std::string& key) const;

        // The selection keeps rendering every frame until cleared, also while the Frame tab is hidden
        void Select(const std::string& key) { m_selection = key; }
        void ClearSelection() { m_selection.clear(); }
        const std::string& GetSelection() const { return m_selection; }
        Texture* GetSelectionView() const;

        // Measures min and max of the shown channels, the result lands in the settings a few frames later
        void RequestAutoRange(const std::string& key) { m_autoRangeKey = key; }
        bool IsAutoRangePending(const std::string& key) const;

        // Runs at the end of every Render, the editor uses it to follow the selection while its panel is hidden
        void SetUpdateCallback(std::function<void()> callback) { m_updateCallback = std::move(callback); }

        static const char* FormatName(DXGI_FORMAT format, bool depth = false);
        static uint32_t ChannelCount(DXGI_FORMAT format);

      private:
        struct Target
        {
            std::unique_ptr<Texture> texture;
            uint32_t width = 0;
            uint32_t height = 0;
        };

        struct Job
        {
            const PreviewSource* source = nullptr;
            Texture* texture = nullptr;
            PreviewSettings settings;
            Target* target = nullptr;
        };

        void GatherSources(Renderer& renderer, TransientResourceCache& cache, std::vector<Texture*>& textures);
        void ReadAutoRange();

        static void EnsureTarget(Target& target, uint32_t width, uint32_t height, const std::string& name);
        void RecordJobs(CommandList& list, Renderer& renderer, std::vector<Job>& jobs, const Job* rangeJob);

        std::vector<PreviewSource> m_sources;
        std::unordered_map<std::string, PreviewSettings> m_settings;

        std::vector<std::string> m_thumbnailRequests;
        std::unordered_map<std::string, Target> m_thumbnails;
        uint32_t m_thumbnailCursor = 0;

        std::string m_selection;
        Target m_selectionTarget;

        std::string m_autoRangeKey;
        std::unique_ptr<GPUBuffer> m_rangeBuffer;
        std::unique_ptr<GPUBuffer> m_rangeReadback[BACK_BUFFER_COUNT];
        std::string m_rangeInFlightKey;
        uint32_t m_rangeInFlightSlot = 0;
        uint64_t m_rangeInFlightFrame = 0;

        std::function<void()> m_updateCallback;

        float m_nearPlane = 0.1f;
        float m_farPlane = 200.0f;
        uint64_t m_frame = 0;
    };
} // namespace Wild

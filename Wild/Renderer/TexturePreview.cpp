#include "Renderer/TexturePreview.hpp"

#include "Core/Engine.hpp"
#include "Renderer/CommandList.hpp"
#include "Renderer/PipelineStateBuilder.hpp"
#include "Renderer/RenderGraph/TransientResourceCache.hpp"
#include "Renderer/Renderer.hpp"
#include "Renderer/Resources/Buffer.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace Wild
{
    namespace
    {
        constexpr uint32_t THUMBNAIL_SIZE = 256;
        constexpr uint32_t THUMBNAILS_PER_FRAME = 8;
        constexpr uint32_t SELECTION_MAX_SIZE = 2048;
        constexpr uint32_t SELECTION_MIN_SIZE = 1024; // Smaller sources are enlarged by a whole factor

        enum SourceDim : uint32_t
        {
            Dim2D,
            Dim2DArray,
            DimCube,
            Dim3D,
            DimCount
        };

        // Matches the cbuffer in Shaders/TexturePreviewCommon.slang
        struct PreviewConstants
        {
            glm::uvec2 dstSize{1, 1};
            glm::uvec2 srcSize{1, 1};
            uint32_t mip = 0;
            uint32_t slice = 0;
            uint32_t channel = 0;
            uint32_t channelCount = 4;
            float rangeMin = 0.0f;
            float rangeScale = 1.0f;
            uint32_t flags = 0;
            uint32_t depthMode = 0;
            float nearPlane = 0.1f;
            float farPlane = 200.0f;
            uint32_t cubeLayout = 0;
            uint32_t padding = 0;
        };

        enum class FormatKind
        {
            Unorm,
            Float,
            Integer
        };

        struct FormatInfo
        {
            DXGI_FORMAT format;
            const char* name;
            uint32_t channels;
            FormatKind kind;
        };

        const FormatInfo FORMATS[] = {
            {DXGI_FORMAT_R32G32B32A32_FLOAT, "RGBA32F", 4, FormatKind::Float},
            {DXGI_FORMAT_R32G32B32A32_UINT, "RGBA32U", 4, FormatKind::Integer},
            {DXGI_FORMAT_R32G32B32A32_SINT, "RGBA32I", 4, FormatKind::Integer},
            {DXGI_FORMAT_R32G32B32_FLOAT, "RGB32F", 3, FormatKind::Float},
            {DXGI_FORMAT_R16G16B16A16_FLOAT, "RGBA16F", 4, FormatKind::Float},
            {DXGI_FORMAT_R16G16B16A16_UNORM, "RGBA16", 4, FormatKind::Unorm},
            {DXGI_FORMAT_R16G16B16A16_SNORM, "RGBA16S", 4, FormatKind::Unorm},
            {DXGI_FORMAT_R16G16B16A16_UINT, "RGBA16U", 4, FormatKind::Integer},
            {DXGI_FORMAT_R16G16B16A16_SINT, "RGBA16I", 4, FormatKind::Integer},
            {DXGI_FORMAT_R32G32_FLOAT, "RG32F", 2, FormatKind::Float},
            {DXGI_FORMAT_R32G32_UINT, "RG32U", 2, FormatKind::Integer},
            {DXGI_FORMAT_R32G32_SINT, "RG32I", 2, FormatKind::Integer},
            {DXGI_FORMAT_R10G10B10A2_UNORM, "RGB10A2", 4, FormatKind::Unorm},
            {DXGI_FORMAT_R10G10B10A2_UINT, "RGB10A2U", 4, FormatKind::Integer},
            {DXGI_FORMAT_R11G11B10_FLOAT, "R11G11B10F", 3, FormatKind::Float},
            {DXGI_FORMAT_R9G9B9E5_SHAREDEXP, "RGB9E5", 3, FormatKind::Float},
            {DXGI_FORMAT_R8G8B8A8_UNORM, "RGBA8", 4, FormatKind::Unorm},
            {DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, "RGBA8 sRGB", 4, FormatKind::Unorm},
            {DXGI_FORMAT_R8G8B8A8_SNORM, "RGBA8S", 4, FormatKind::Unorm},
            {DXGI_FORMAT_R8G8B8A8_UINT, "RGBA8U", 4, FormatKind::Integer},
            {DXGI_FORMAT_R8G8B8A8_SINT, "RGBA8I", 4, FormatKind::Integer},
            {DXGI_FORMAT_B8G8R8A8_UNORM, "BGRA8", 4, FormatKind::Unorm},
            {DXGI_FORMAT_B8G8R8A8_UNORM_SRGB, "BGRA8 sRGB", 4, FormatKind::Unorm},
            {DXGI_FORMAT_R16G16_FLOAT, "RG16F", 2, FormatKind::Float},
            {DXGI_FORMAT_R16G16_UNORM, "RG16", 2, FormatKind::Unorm},
            {DXGI_FORMAT_R16G16_SNORM, "RG16S", 2, FormatKind::Unorm},
            {DXGI_FORMAT_R16G16_UINT, "RG16U", 2, FormatKind::Integer},
            {DXGI_FORMAT_R16G16_SINT, "RG16I", 2, FormatKind::Integer},
            {DXGI_FORMAT_R32_FLOAT, "R32F", 1, FormatKind::Float},
            {DXGI_FORMAT_R32_UINT, "R32U", 1, FormatKind::Integer},
            {DXGI_FORMAT_R32_SINT, "R32I", 1, FormatKind::Integer},
            {DXGI_FORMAT_D32_FLOAT, "D32F", 1, FormatKind::Float},
            {DXGI_FORMAT_R8G8_UNORM, "RG8", 2, FormatKind::Unorm},
            {DXGI_FORMAT_R8G8_UINT, "RG8U", 2, FormatKind::Integer},
            {DXGI_FORMAT_R16_FLOAT, "R16F", 1, FormatKind::Float},
            {DXGI_FORMAT_R16_UNORM, "R16", 1, FormatKind::Unorm},
            {DXGI_FORMAT_R16_UINT, "R16U", 1, FormatKind::Integer},
            {DXGI_FORMAT_R16_SINT, "R16I", 1, FormatKind::Integer},
            {DXGI_FORMAT_R8_UNORM, "R8", 1, FormatKind::Unorm},
            {DXGI_FORMAT_R8_UINT, "R8U", 1, FormatKind::Integer},
            {DXGI_FORMAT_R8_SINT, "R8I", 1, FormatKind::Integer},
        };

        const FormatInfo* FindFormat(DXGI_FORMAT format)
        {
            for (const FormatInfo& info : FORMATS)
            {
                if (info.format == format) return &info;
            }
            return nullptr;
        }

        bool ContainsNoCase(const std::string& text, const char* needle)
        {
            auto it = std::search(text.begin(), text.end(), needle, needle + std::strlen(needle), [](char a, char b) {
                return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
            });
            return it != text.end();
        }

        const char* UnsupportedReason(const PreviewSource& source)
        {
            if ((source.desc.flag & TextureDesc::shaderResource) == 0) return "No shader resource view";
            if (source.desc.type == TextureType::TEXTURE_1D || source.desc.type == TextureType::SKYBOX)
                return "Unsupported texture type";
            if (source.desc.width == 0 || source.desc.height == 0) return "Empty texture";

            const FormatInfo* format = FindFormat(source.desc.format);
            if (format && format->kind == FormatKind::Integer) return "Integer format";
            return nullptr;
        }

        SourceDim DimOf(const PreviewSource& source)
        {
            if (source.IsCube()) return DimCube;
            if (source.IsVolume()) return Dim3D;
            if (source.IsArray()) return Dim2DArray;
            return Dim2D;
        }

        glm::uvec2 MipSize(const TextureDesc& desc, uint32_t mip)
        {
            return {std::max(1u, desc.width >> mip), std::max(1u, desc.height >> mip)};
        }

        // Settings clamped to what the source has now, it may have been recreated with fewer mips or slices
        PreviewSettings Clamped(const PreviewSource& source, PreviewSettings settings)
        {
            settings.mip = std::min(settings.mip, std::max(source.desc.mips, 1u) - 1);

            uint32_t slices = 1;
            if (source.IsArray()) slices = source.desc.depthOrArray;
            else if (source.IsVolume()) slices = std::max(1u, source.desc.depthOrArray >> settings.mip);
            else if (source.IsCube()) slices = 6;
            settings.slice = std::min(settings.slice, slices - 1);

            return settings;
        }

        glm::uvec2 LayoutSize(const PreviewSource& source, const PreviewSettings& settings)
        {
            const glm::uvec2 size = MipSize(source.desc, settings.mip);
            if (!source.IsCube()) return size;

            switch (settings.cubeLayout)
            {
            case PreviewCubeLayout::Cross: return size * glm::uvec2(4, 3);
            case PreviewCubeLayout::LatLong: return size * glm::uvec2(4, 2);
            default: return size;
            }
        }

        glm::uvec2 ScaleTo(glm::uvec2 size, float scale)
        {
            return glm::max(glm::uvec2(glm::round(glm::vec2(size) * scale)), glm::uvec2(1));
        }

        glm::uvec2 SelectionSize(glm::uvec2 size)
        {
            const uint32_t longSide = std::max(size.x, size.y);
            if (longSide > SELECTION_MAX_SIZE) return ScaleTo(size, float(SELECTION_MAX_SIZE) / float(longSide));
            return size * std::max(1u, SELECTION_MIN_SIZE / longSide);
        }

        glm::uvec2 ThumbnailSize(glm::uvec2 size)
        {
            return ScaleTo(size, float(THUMBNAIL_SIZE) / float(std::max(size.x, size.y)));
        }

        PreviewConstants MakeConstants(const PreviewSource& source, const PreviewSettings& settings, glm::uvec2 dstSize,
                                       float nearPlane, float farPlane)
        {
            PreviewConstants rc{};
            rc.dstSize = dstSize;
            rc.srcSize = MipSize(source.desc, settings.mip);
            rc.mip = settings.mip;
            rc.slice = settings.slice;
            rc.channel = static_cast<uint32_t>(settings.channel);
            rc.channelCount = source.IsDepth() ? 1u : TexturePreview::ChannelCount(source.desc.format);

            float width = settings.rangeMax - settings.rangeMin;
            if (std::abs(width) < 1e-20f) width = 1e-20f;
            rc.rangeMin = settings.rangeMin;
            rc.rangeScale = std::exp2(settings.exposure) / width;

            if (source.IsDepth()) rc.flags |= 1;
            else if (settings.gamma) rc.flags |= 2;

            rc.depthMode = static_cast<uint32_t>(settings.depthMode);
            rc.nearPlane = nearPlane;
            rc.farPlane = farPlane;
            rc.cubeLayout = static_cast<uint32_t>(settings.cubeLayout);
            return rc;
        }

        std::shared_ptr<PipelineState> GetPreviewPipeline(Renderer& renderer, SourceDim dim, bool range)
        {
            static const char* DIM_NAMES[DimCount] = {"2D", "2D array", "cube", "3D"};

            const std::string key = std::string(range ? "Texture preview range " : "Texture preview ") + DIM_NAMES[dim];
            if (renderer.HasPipelineInCache(key)) return renderer.GetPipeline(key);

            PipelineStateSettings settings{};
            settings.shaderState.computeShader = engine.GetShaderTracker()->GetOrCreateShader(
                range ? "Shaders/TexturePreviewRange.slang" : "Shaders/TexturePreview.slang",
                {{"SOURCE_DIM", std::to_string(static_cast<uint32_t>(dim))}});

            std::vector<Uniform> uniforms;
            uniforms.emplace_back(Uniform{0, 0, RootParams::RootResourceType::Constants, sizeof(PreviewConstants)});

            Uniform source{0, 0, RootParams::RootResourceType::DescriptorTable};
            CD3DX12_DESCRIPTOR_RANGE srvRange{};
            srvRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE);
            source.ranges.emplace_back(srvRange);
            uniforms.emplace_back(source);

            Uniform output{0, 0, RootParams::RootResourceType::DescriptorTable};
            CD3DX12_DESCRIPTOR_RANGE uavRange{};
            uavRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE);
            output.ranges.emplace_back(uavRange);
            uniforms.emplace_back(output);

            Uniform pointSampler{0, 0, RootParams::RootResourceType::StaticSampler};
            pointSampler.samplerState.filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
            pointSampler.samplerState.addressMode = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            pointSampler.samplerState.addressModeW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            uniforms.emplace_back(pointSampler);

            return renderer.GetOrCreatePipeline(key, PipelineStateType::Compute, settings, uniforms);
        }
    } // namespace

    TexturePreview::TexturePreview() = default;
    TexturePreview::~TexturePreview() = default;

    const char* TexturePreview::FormatName(DXGI_FORMAT format, bool depth)
    {
        if (depth && format == DXGI_FORMAT_R32_FLOAT) return "D32F";

        const FormatInfo* info = FindFormat(format);
        return info ? info->name : "Other format";
    }

    uint32_t TexturePreview::ChannelCount(DXGI_FORMAT format)
    {
        const FormatInfo* info = FindFormat(format);
        return info ? info->channels : 4;
    }

    const PreviewSource* TexturePreview::FindSource(const std::string& key) const
    {
        for (const PreviewSource& source : m_sources)
        {
            if (source.key == key) return &source;
        }
        return nullptr;
    }

    PreviewSettings& TexturePreview::GetSettings(const PreviewSource& source)
    {
        auto it = m_settings.find(source.key);
        if (it != m_settings.end()) return it->second;

        ResetSettings(source);
        return m_settings[source.key];
    }

    void TexturePreview::ResetSettings(const PreviewSource& source)
    {
        PreviewSettings settings{};

        // Shadow maps are orthographic, their raw depth already reads well
        settings.depthMode = ContainsNoCase(source.name, "shadow") ? PreviewDepthMode::Raw : PreviewDepthMode::Log;

        const FormatInfo* format = FindFormat(source.desc.format);
        settings.gamma = !source.IsDepth() && format && format->kind == FormatKind::Float && format->channels >= 3;

        ResetRange(source, settings);
        m_settings[source.key] = settings;
    }

    void TexturePreview::ResetRange(const PreviewSource& source, PreviewSettings& settings) const
    {
        settings.rangeMin = 0.0f;
        settings.rangeMax = (source.IsDepth() && settings.depthMode == PreviewDepthMode::Linear) ? m_farPlane : 1.0f;
        settings.exposure = 0.0f;
    }

    Texture* TexturePreview::GetThumbnail(const std::string& key) const
    {
        auto it = m_thumbnails.find(key);
        return it != m_thumbnails.end() ? it->second.texture.get() : nullptr;
    }

    Texture* TexturePreview::GetSelectionView() const
    {
        return m_selection.empty() ? nullptr : m_selectionTarget.texture.get();
    }

    bool TexturePreview::IsAutoRangePending(const std::string& key) const
    {
        return !key.empty() && (m_autoRangeKey == key || m_rangeInFlightKey == key);
    }

    void TexturePreview::GatherSources(Renderer& renderer, TransientResourceCache& cache, std::vector<Texture*>& textures)
    {
        m_sources.clear();
        textures.clear();

        auto add = [&](std::string key, Texture& texture, bool persistent) {
            PreviewSource source;
            source.key = std::move(key);
            source.desc = texture.GetDesc();
            source.name = source.desc.name;
            source.persistent = persistent;
            source.unsupported = UnsupportedReason(source);
            m_sources.push_back(std::move(source));
            textures.push_back(&texture);
        };

        const std::pair<const char*, Texture*> persistent[] = {
            {"irradianceMap", renderer.irradianceMap},
            {"specularMap", renderer.specularMap},
            {"brdfLut", renderer.brdfLut},
            {"environmentMap", renderer.environmentMap},
        };

        struct GraphTexture
        {
            std::string sortName;
            std::string key;
            Texture* texture;
        };

        // Persistent textures that also live in the cache are only listed once, as persistent
        std::vector<GraphTexture> graphTextures;
        cache.ForEachTexture([&](const std::string& key, Texture& texture) {
            for (const auto& entry : persistent)
            {
                if (entry.second == &texture) return;
            }

            std::string sortName = texture.GetDesc().name;
            for (char& c : sortName)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            graphTextures.push_back({std::move(sortName), key, &texture});
        });

        // The cache is unordered, sort by name so the grid doesn't shuffle between frames
        std::sort(graphTextures.begin(), graphTextures.end(), [](const GraphTexture& a, const GraphTexture& b) {
            return a.sortName != b.sortName ? a.sortName < b.sortName : a.key < b.key;
        });

        for (const GraphTexture& entry : graphTextures)
        {
            add("graph:" + entry.key, *entry.texture, false);
        }

        for (const auto& entry : persistent)
        {
            if (entry.second) add(std::string("persistent:") + entry.first, *entry.second, true);
        }
    }

    void TexturePreview::EnsureTarget(Target& target, uint32_t width, uint32_t height, const std::string& name)
    {
        if (target.texture && target.width == width && target.height == height) return;

        TextureDesc desc;
        desc.width = width;
        desc.height = height;
        desc.format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.usage = TextureDesc::gpuOnly;
        desc.flag = static_cast<TextureDesc::ViewFlag>(TextureDesc::readWrite | TextureDesc::shaderResource);
        desc.name = name;

        // The old texture goes through the deferred release, frames in flight may still draw it
        target.texture = std::make_unique<Texture>(desc);
        target.width = width;
        target.height = height;
    }

    void TexturePreview::ReadAutoRange()
    {
        if (m_rangeInFlightKey.empty()) return;

        // BeginFrame waited for the last frame that used this back buffer, so the copy has landed
        const uint32_t slot = m_rangeInFlightSlot;
        if (m_frame <= m_rangeInFlightFrame || engine.GetGfxContext()->GetBackBufferIndex() != slot) return;

        float result[4]{1.0f, 0.0f, 0.0f, 0.0f};
        void* data = nullptr;
        D3D12_RANGE readRange{0, sizeof(result)};
        ID3D12Resource* readback = m_rangeReadback[slot]->GetBuffer();
        if (SUCCEEDED(readback->Map(0, &readRange, &data)))
        {
            std::memcpy(result, data, sizeof(result));
            D3D12_RANGE writeRange{0, 0};
            readback->Unmap(0, &writeRange);
        }

        auto it = m_settings.find(m_rangeInFlightKey);
        const float lowest = result[0];
        const float highest = result[1];
        if (it != m_settings.end() && std::isfinite(lowest) && std::isfinite(highest) && lowest <= highest)
        {
            it->second.rangeMin = lowest;
            it->second.rangeMax = highest > lowest ? highest : lowest + std::max(std::abs(lowest) * 1e-3f, 1e-6f);
            it->second.exposure = 0.0f;
        }

        m_rangeInFlightKey.clear();
    }

    void TexturePreview::Render(CommandList& list, Renderer& renderer, TransientResourceCache& cache)
    {
        m_frame++;
        ReadAutoRange();

        const glm::vec4 nearFar = renderer.GetSceneData().nearFarFovAspect;
        m_nearPlane = std::max(nearFar.x, 1e-4f);
        m_farPlane = std::max(nearFar.y, m_nearPlane * 2.0f);

        std::vector<Texture*> textures;
        GatherSources(renderer, cache, textures);

        auto findIndex = [&](const std::string& key) -> int {
            for (size_t i = 0; i < m_sources.size(); i++)
            {
                if (m_sources[i].key == key) return static_cast<int>(i);
            }
            return -1;
        };

        auto makeJob = [&](int index) {
            Job job;
            job.source = &m_sources[index];
            job.texture = textures[index];
            job.settings = Clamped(m_sources[index], GetSettings(m_sources[index]));
            return job;
        };

        for (auto it = m_thumbnails.begin(); it != m_thumbnails.end();)
        {
            if (findIndex(it->first) < 0) it = m_thumbnails.erase(it);
            else ++it;
        }

        std::vector<Job> jobs;

        if (!m_selection.empty())
        {
            const int index = findIndex(m_selection);
            if (index < 0 || m_sources[index].unsupported) { m_selection.clear(); }
            else
            {
                Job job = makeJob(index);
                const glm::uvec2 size = SelectionSize(LayoutSize(*job.source, job.settings));
                EnsureTarget(m_selectionTarget, size.x, size.y, "Texture preview");
                job.target = &m_selectionTarget;
                jobs.push_back(job);
            }
        }

        if (m_selection.empty() && m_selectionTarget.texture) m_selectionTarget = Target{};

        // Thumbnails that don't exist yet go first, the rest share what is left of the budget round robin
        {
            std::vector<int> missing;
            std::vector<int> existing;
            for (const std::string& key : m_thumbnailRequests)
            {
                const int index = findIndex(key);
                if (index < 0 || m_sources[index].unsupported) continue;
                if (std::find(missing.begin(), missing.end(), index) != missing.end()) continue;
                if (std::find(existing.begin(), existing.end(), index) != existing.end()) continue;
                (m_thumbnails.count(key) ? existing : missing).push_back(index);
            }
            m_thumbnailRequests.clear();

            uint32_t budget = THUMBNAILS_PER_FRAME;
            std::vector<int> chosen;
            for (int index : missing)
            {
                if (budget == 0) break;
                chosen.push_back(index);
                budget--;
            }

            const uint32_t count = std::min<uint32_t>(budget, static_cast<uint32_t>(existing.size()));
            for (uint32_t i = 0; i < count; i++)
            {
                chosen.push_back(existing[(m_thumbnailCursor + i) % existing.size()]);
            }
            m_thumbnailCursor += count;

            for (int index : chosen)
            {
                Job job = makeJob(index);
                const glm::uvec2 size = ThumbnailSize(LayoutSize(*job.source, job.settings));
                Target& target = m_thumbnails[job.source->key];
                EnsureTarget(target, size.x, size.y, "Texture thumbnail: " + job.source->name);
                job.target = &target;
                jobs.push_back(job);
            }
        }

        Job rangeJob;
        bool measureRange = false;
        if (!m_autoRangeKey.empty() && m_rangeInFlightKey.empty())
        {
            const int index = findIndex(m_autoRangeKey);
            if (index >= 0 && !m_sources[index].unsupported)
            {
                rangeJob = makeJob(index);
                measureRange = true;
            }
            else
            {
                m_autoRangeKey.clear();
            }
        }

        if (!jobs.empty() || measureRange) RecordJobs(list, renderer, jobs, measureRange ? &rangeJob : nullptr);

        if (measureRange)
        {
            m_rangeInFlightKey = m_autoRangeKey;
            m_rangeInFlightSlot = engine.GetGfxContext()->GetBackBufferIndex();
            m_rangeInFlightFrame = m_frame;
            m_autoRangeKey.clear();
        }

        if (m_updateCallback) m_updateCallback();
    }

    void TexturePreview::RecordJobs(CommandList& list, Renderer& renderer, std::vector<Job>& jobs, const Job* rangeJob)
    {
        auto commandList = list.GetList();

        // Raw barriers that leave the tracked state alone, every source goes back to where it was below
        std::vector<D3D12_RESOURCE_BARRIER> barriers;
        std::vector<Texture*> sources;
        auto addSource = [&](Texture* texture) {
            if (std::find(sources.begin(), sources.end(), texture) != sources.end()) return;
            sources.push_back(texture);

            const D3D12_RESOURCE_STATES before = texture->GetState();
            if (before & D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) return;

            // Read states can be combined, anything else is left for the duration of the previews
            constexpr D3D12_RESOURCE_STATES readStates = D3D12_RESOURCE_STATE_GENERIC_READ | D3D12_RESOURCE_STATE_DEPTH_READ;
            const bool readOnly = before != D3D12_RESOURCE_STATE_COMMON && (before & ~readStates) == 0;
            const D3D12_RESOURCE_STATES after = readOnly ? (before | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE)
                                                         : D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;

            barriers.push_back(CD3DX12_RESOURCE_BARRIER::Transition(texture->GetResource(), before, after));
        };

        for (const Job& job : jobs)
        {
            addSource(job.texture);
        }
        if (rangeJob) addSource(rangeJob->texture);

        if (!barriers.empty()) commandList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());

        for (uint32_t dim = 0; dim < DimCount; dim++)
        {
            bool begun = false;
            for (const Job& job : jobs)
            {
                if (DimOf(*job.source) != dim) continue;

                if (!begun)
                {
                    list.SetPipelineState(GetPreviewPipeline(renderer, static_cast<SourceDim>(dim), false));
                    list.BeginRender();
                    begun = true;
                }

                const glm::uvec2 dstSize{job.target->width, job.target->height};
                PreviewConstants rc = MakeConstants(*job.source, job.settings, dstSize, m_nearPlane, m_farPlane);

                list.SetRootConstant<PreviewConstants>(0, rc);
                commandList->SetComputeRootDescriptorTable(1, job.texture->GetSrv()->GetGpuHandle());
                list.SetUnorderedAccessView(2, job.target->texture.get());
                list.Dispatch((dstSize.x + 7) / 8, (dstSize.y + 7) / 8, 1);
            }

            if (begun) list.EndRender();
        }

        if (rangeJob)
        {
            if (!m_rangeBuffer)
            {
                BufferDesc desc{};
                desc.size = sizeof(float) * 4;
                desc.stride = sizeof(float) * 4;
                desc.usage = BufferUsage::ShaderWrite | BufferUsage::CopySrc;
                desc.access = MemoryAccess::GpuOnly;
                desc.name = "Texture preview range";
                m_rangeBuffer = std::make_unique<GPUBuffer>(desc);

                for (auto& readback : m_rangeReadback)
                {
                    BufferDesc readbackDesc{};
                    readbackDesc.size = sizeof(float) * 4;
                    readbackDesc.usage = BufferUsage::CopyDst;
                    readbackDesc.access = MemoryAccess::GpuToCpu;
                    readbackDesc.name = "Texture preview range readback";
                    readback = std::make_unique<GPUBuffer>(readbackDesc);
                }
            }

            list.SetPipelineState(GetPreviewPipeline(renderer, DimOf(*rangeJob->source), true));
            list.BeginRender();

            PreviewConstants rc = MakeConstants(*rangeJob->source, rangeJob->settings, {1, 1}, m_nearPlane, m_farPlane);
            list.SetRootConstant<PreviewConstants>(0, rc);
            commandList->SetComputeRootDescriptorTable(1, rangeJob->texture->GetSrv()->GetGpuHandle());
            m_rangeBuffer->Transition(list, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
            commandList->SetComputeRootDescriptorTable(2, m_rangeBuffer->GetUAView()->GetGpuHandle());
            list.Dispatch(1, 1, 1);

            list.EndRender();

            m_rangeBuffer->Transition(list, D3D12_RESOURCE_STATE_COPY_SOURCE);
            GPUBuffer& readback = *m_rangeReadback[engine.GetGfxContext()->GetBackBufferIndex()];
            commandList->CopyBufferRegion(readback.GetBuffer(), 0, m_rangeBuffer->GetBuffer(), 0, sizeof(float) * 4);
        }

        for (D3D12_RESOURCE_BARRIER& barrier : barriers)
        {
            std::swap(barrier.Transition.StateBefore, barrier.Transition.StateAfter);
        }
        if (!barriers.empty()) commandList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());

        // ImGui samples the previews in the pixel shader later in this command list
        for (const Job& job : jobs)
        {
            job.target->texture->Transition(list, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        }
    }
} // namespace Wild

#pragma once

#include "Renderer/RenderGraph/RenderGraph.hpp"
#include "Renderer/Renderer.hpp"

namespace Wild
{
    struct GBufferPassData
    {
        Texture* albedoRoughnessTexture;
        Texture* normalMetallicTexture;
        Texture* emissiveTexture;
        Texture* depthTexture;
    };

    // Owns and clears the G-buffer, so every pass that draws into it can be turned off
    class GBufferPass : public RenderFeature
    {
      public:
        virtual void Add(Renderer& renderer, RenderGraph& rg) override;
        virtual void Update(const float dt) override {}
    };
} // namespace Wild

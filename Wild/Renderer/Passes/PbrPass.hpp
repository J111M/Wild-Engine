#pragma once

#include "Renderer/RenderGraph/RenderGraph.hpp"
#include "Renderer/Renderer.hpp"

#include "Renderer/Passes/CascadedShadowPass.hpp"
#include "Renderer/Passes/ClusteredLightPass.hpp"

#include "Renderer/Resources/LightTypes.hpp"

namespace Wild
{
    struct PbrPassData
    {
        Texture* finalTexture;
        Texture* depthTexture;
        std::shared_ptr<GPUBuffer> pointlights;
    };

    struct PBRData
    {
        glm::vec4 lightDirectionIntensity = glm::vec4(-0.3, 14.0, -2.5, 1.0f);
        glm::vec4 lightColorIntensity = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
        uint32_t viewMode = 0;
        float lightCutoff = POINT_LIGHT_CUTOFF;
        glm::vec2 screenDimensions{};
    };

    struct EnvironmentData
    {
        uint32_t irradianceView{};
        uint32_t specularView{};
        uint32_t brdfView{};
    };

    struct PbrRootConstants
    {
        uint32_t emissiveView{};
        uint32_t albedoView{};
        uint32_t normalView{};
        uint32_t depthView{};
        uint32_t shadowMapView[SHADOWMAP_CASCADES];
        float depthBias = 0.05f;
        uint32_t probeDataView{};
    };

    class PbrPass : public RenderFeature
    {
      public:
        PbrPass();
        ~PbrPass() {};

        virtual void Add(Renderer& renderer, RenderGraph& rg) override;
        virtual void Update(const float dt) override;

      private:
        PbrRootConstants m_rc{};
        PBRData m_pbrData{};

        std::unique_ptr<ClusteredLightPass> m_clusteredLightPass;

        PerFrame<std::unique_ptr<GPUBuffer>> m_pbrDataBuffer;
        PerFrame<std::unique_ptr<GPUBuffer>> m_environmentData;
    };
} // namespace Wild

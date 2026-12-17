#pragma once

#include "Renderer/RenderGraph/RenderGraph.hpp"
#include "Renderer/Renderer.hpp"

 #include "Renderer/Resources/LightTypes.hpp"

namespace Wild
{
    constexpr uint32_t CLUSTER_GRID_X = 12;
    constexpr uint32_t CLUSTER_GRID_Y = 12;
    constexpr uint32_t CLUSTER_GRID_Z = 24;
    constexpr uint32_t CLUSTER_COUNT = CLUSTER_GRID_X * CLUSTER_GRID_Y * CLUSTER_GRID_Z;
    constexpr uint32_t MAX_LIGHTS_PER_CLUSTER = 100;

    struct Cluster
    {
        glm::vec4 minPoint; // View space AABB
        glm::vec4 maxPoint;
        uint32_t count;
        uint32_t lightIndices[MAX_LIGHTS_PER_CLUSTER];
        uint32_t padding[3];
    };

    struct ClusterRootConstants
    {
        glm::vec2 screenDimensions{};
    };

    struct LightAssignmentRootConstants
    {
        uint32_t numOfPointLights{};
        float lightCutoff = POINT_LIGHT_CUTOFF;
    };

    struct ClusteredPassData
    {
        std::shared_ptr<GPUBuffer> clusterBuffer;
    };

    struct LightAssignmentPassData
    {
        std::shared_ptr<GPUBuffer> clusterBuffer;
        std::shared_ptr<GPUBuffer> pointLights;
    };

    class ClusteredLightPass : public RenderFeature
    {
      public:
        ClusteredLightPass();
        ~ClusteredLightPass() {};

        virtual void Add(Renderer& renderer, RenderGraph& rg) override;
        virtual void Update(const float dt) override {};

        const std::shared_ptr<GPUBuffer>& GetClusterBuffer() const { return m_clusterBuffer; }

      private:
        // Writes the view space bounds of every cluster, skipped while the projection and screen size stay the same
        void BuildClustersPass(Renderer& renderer, RenderGraph& rg);

        // Tests every point light against every cluster and stores the indices of the lights that reach it, every frame
        void AssignLightsPass(Renderer& renderer, RenderGraph& rg);

        ClusterRootConstants m_clusterRC{};
        LightAssignmentRootConstants m_lightAssignmentRC{};
        std::shared_ptr<GPUBuffer> m_clusterBuffer;

        // The clusters only depend on the projection and screen size, so they are rebuilt when those change
        bool m_rebuildClusters = true;
        glm::vec4 m_lastNearFarFovAspect{};
    };
} // namespace Wild

#pragma once

#include "Renderer/RenderGraph/RenderGraph.hpp"
#include "Renderer/Renderer.hpp"

namespace Wild
{
    // Mirrors Shaders/Clustered/ClusteredCompute.slang, keep both in sync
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
    };

    struct ClusterRootConstants
    {
        glm::vec2 screenDimensions{};
    };

    struct ClusteredPassData
    {
        std::shared_ptr<GPUBuffer> clusterBuffer;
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
        ClusterRootConstants m_clusterRC{};
        std::shared_ptr<GPUBuffer> m_clusterBuffer;

        // The clusters only depend on the projection and screen size, so they are rebuilt when those change
        bool m_rebuildClusters = true;
        glm::vec4 m_lastNearFarFovAspect{};
    };
} // namespace Wild

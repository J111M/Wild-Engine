#include "Renderer/Passes/ClusteredLightPass.hpp"

namespace Wild
{
    ClusteredLightPass::ClusteredLightPass()
    {
        BufferDesc desc{};
        desc.size = static_cast<uint64_t>(sizeof(Cluster)) * CLUSTER_COUNT;
        desc.stride = sizeof(Cluster);
        desc.usage = BufferUsage::ShaderWrite | BufferUsage::ShaderRead;
        desc.access = MemoryAccess::GpuOnly;
        desc.name = "Cluster buffer";
        m_clusterBuffer = std::make_shared<GPUBuffer>(desc);
    }

    void ClusteredLightPass::Add(Renderer& renderer, RenderGraph& rg)
    {
        auto* passData = rg.AllocatePassData<ClusteredPassData>();
        passData->clusterBuffer = m_clusterBuffer;

        // Rebuild when the fov, aspect, near/far or resolution changed
        const glm::vec2 screenDimensions =
            glm::vec2(engine.GetGfxContext()->GetWidth(), engine.GetGfxContext()->GetHeight());
        const glm::vec4& nearFarFovAspect = GetSceneData().nearFarFovAspect;

        if (screenDimensions != m_clusterRC.screenDimensions || nearFarFovAspect != m_lastNearFarFovAspect)
        {
            m_clusterRC.screenDimensions = screenDimensions;
            m_lastNearFarFovAspect = nearFarFovAspect;
            m_rebuildClusters = true;
        }

        rg.AddPass<ClusteredPassData>(
            "Clustered light pass", PassType::Compute, [&renderer, this](const ClusteredPassData& passData, CommandList& list) {
                if (!m_rebuildClusters) return;

                PipelineStateSettings settings{};
                settings.shaderState.computeShader =
                    engine.GetShaderTracker()->GetOrCreateShader("Shaders/Clustered/ClusteredCompute.slang");

                std::vector<Uniform> uniforms;

                Uniform rootConstantUni{0, 0, RootParams::RootResourceType::Constants, sizeof(ClusterRootConstants)};
                uniforms.emplace_back(rootConstantUni);

                Uniform sceneCameraUni{1, 0, RootParams::RootResourceType::ConstantBufferView};
                uniforms.emplace_back(sceneCameraUni);

                Uniform clusterBufferUni{0, 0, RootParams::RootResourceType::UnorderedAccessView};
                uniforms.emplace_back(clusterBufferUni);

                auto& pipeline =
                    renderer.GetOrCreatePipeline("Clustered light pass", PipelineStateType::Compute, settings, uniforms);
                list.SetPipelineState(pipeline);
                list.BeginRender();

                list.SetRootConstant<ClusterRootConstants>(0, m_clusterRC);
                list.SetConstantBufferView(1, GetSceneDataAddress());
                list.SetUnorderedAccessView(2, passData.clusterBuffer.get());

                // One thread per cluster, the shader uses 4x4x4 groups
                list.Dispatch((CLUSTER_GRID_X + 3) / 4, (CLUSTER_GRID_Y + 3) / 4, (CLUSTER_GRID_Z + 3) / 4);

                list.EndRender();

                D3D12_RESOURCE_BARRIER uavBarrier = {};
                uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                uavBarrier.UAV.pResource = passData.clusterBuffer->GetBuffer();
                list.GetList()->ResourceBarrier(1, &uavBarrier);

                m_rebuildClusters = false;
            });
    }
} // namespace Wild

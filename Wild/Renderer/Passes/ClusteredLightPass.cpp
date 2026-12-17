#include "Renderer/Passes/ClusteredLightPass.hpp"

#include "Systems/LightSystem.hpp"

namespace Wild
{
    // Must match numthreads in AssignLightsCompute.slang
    constexpr uint32_t LIGHT_ASSIGNMENT_GROUP_SIZE = 128;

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
        BuildClustersPass(renderer, rg);
        AssignLightsPass(renderer, rg);
    }

    void ClusteredLightPass::BuildClustersPass(Renderer& renderer, RenderGraph& rg)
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
            "Build light clusters pass", PassType::Compute, [&renderer, this](const ClusteredPassData& passData, CommandList& list) {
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
                    renderer.GetOrCreatePipeline("Build light clusters pass", PipelineStateType::Compute, settings, uniforms);
                list.SetPipelineState(pipeline);
                list.BeginRender();

                passData.clusterBuffer->Transition(list, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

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

    void ClusteredLightPass::AssignLightsPass(Renderer& renderer, RenderGraph& rg)
    {
        auto* passData = rg.AllocatePassData<LightAssignmentPassData>();
        auto* clusterData = rg.GetPassData<LightAssignmentPassData, ClusteredPassData>();

        auto& lightSystem = renderer.GetSystems().GetSystem<LightSystem>();
        passData->clusterBuffer = clusterData->clusterBuffer;
        passData->pointLights = lightSystem.GetPointLightBuffer();
        m_lightAssignmentRC.numOfPointLights = lightSystem.GetPointLightCount();

        rg.AddPass<LightAssignmentPassData>(
            "Assign lights to clusters pass",
            PassType::Compute,
            [&renderer, this](const LightAssignmentPassData& passData, CommandList& list) {
                PipelineStateSettings settings{};
                settings.shaderState.computeShader =
                    engine.GetShaderTracker()->GetOrCreateShader("Shaders/Clustered/AssignLightsCompute.slang");

                std::vector<Uniform> uniforms;

                Uniform rootConstantUni{0, 0, RootParams::RootResourceType::Constants, sizeof(LightAssignmentRootConstants)};
                uniforms.emplace_back(rootConstantUni);

                Uniform sceneCameraUni{1, 0, RootParams::RootResourceType::ConstantBufferView};
                uniforms.emplace_back(sceneCameraUni);

                Uniform pointLightUni{0, 0, RootParams::RootResourceType::ShaderResourceView};
                uniforms.emplace_back(pointLightUni);

                Uniform clusterBufferUni{0, 0, RootParams::RootResourceType::UnorderedAccessView};
                uniforms.emplace_back(clusterBufferUni);

                auto& pipeline = renderer.GetOrCreatePipeline(
                    "Assign lights to clusters pass", PipelineStateType::Compute, settings, uniforms);
                list.SetPipelineState(pipeline);
                list.BeginRender();

                // The pbr pass left it readable last frame
                passData.clusterBuffer->Transition(list, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

                list.SetRootConstant<LightAssignmentRootConstants>(0, m_lightAssignmentRC);
                list.SetConstantBufferView(1, GetSceneDataAddress());
                list.SetShaderResourceView(2, passData.pointLights.get());
                list.SetUnorderedAccessView(3, passData.clusterBuffer.get());

                // One thread per cluster
                list.Dispatch((CLUSTER_COUNT + LIGHT_ASSIGNMENT_GROUP_SIZE - 1) / LIGHT_ASSIGNMENT_GROUP_SIZE);

                list.EndRender();

                // The light lists have to be written before a later pass reads them
                D3D12_RESOURCE_BARRIER uavBarrier = {};
                uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                uavBarrier.UAV.pResource = passData.clusterBuffer->GetBuffer();
                list.GetList()->ResourceBarrier(1, &uavBarrier);
            });
    }
} // namespace Wild

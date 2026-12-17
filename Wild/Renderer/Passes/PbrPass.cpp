#include "Renderer/Passes/PbrPass.hpp"
#include "Editor/SettingsUI.hpp"
#include "Renderer/Passes/DDGIPass.hpp"
#include "Renderer/Passes/DeferredPass.hpp"

#include "Systems/LightSystem.hpp"
#include "Systems/ProbeSystem.hpp"

namespace Wild
{
    PbrPass::PbrPass()
    {
        {
            BufferDesc desc{};
            desc.size = sizeof(PBRData);
            desc.usage = BufferUsage::Constant;
            desc.access = MemoryAccess::CpuToGpu;
            for (auto& buffer : m_pbrDataBuffer)
                buffer = std::make_unique<GPUBuffer>(desc);
        }

        {
            BufferDesc desc{};
            desc.size = sizeof(EnvironmentData);
            desc.usage = BufferUsage::Constant;
            desc.access = MemoryAccess::CpuToGpu;
            for (auto& buffer : m_environmentData)
                buffer = std::make_unique<GPUBuffer>(desc);
        }

        m_clusteredLightPass = std::make_unique<ClusteredLightPass>();
    }

    void PbrPass::Update(const float dt)
    {
        m_clusteredLightPass->Update(dt);

        auto ecs = engine.GetECS();

        m_pbrData.screenDimensions = glm::vec2(engine.GetGfxContext()->GetWidth(), engine.GetGfxContext()->GetHeight());

        engine.GetImGui()->SetRenderSettings("Lighting", 0, [this]() {
            const char* debugModes[] = {"None", "Shadow Mask", "Normals", "Direct + Albedo", "IBL Instead of DDGI", "DDGI Irradiance", "Depth", "Lights Per Cluster"};

            SettingsUI::Combo("Debug View Mode", (int*)&m_pbrData.viewMode, debugModes, IM_ARRAYSIZE(debugModes));
        });

        auto view = ecs->View<DirectionalLight>();
        for (auto entity : view)
        {
            auto& directionalLight = ecs->GetComponent<DirectionalLight>(entity);

            m_pbrData.lightDirectionIntensity = glm::vec4(directionalLight.direction, directionalLight.colorIntensity.a);
            m_pbrData.lightColorIntensity = directionalLight.colorIntensity;
            break;
        }

        m_pbrDataBuffer.Get()->Allocate(&m_pbrData, sizeof(m_pbrData));
    }

    void PbrPass::Add(Renderer& renderer, RenderGraph& rg)
    {
        m_clusteredLightPass->Add(renderer, rg);

        auto* passData = rg.AllocatePassData<PbrPassData>();
        auto* deferredData = rg.GetPassData<PbrPassData, DeferredPassData>();
        auto* shadowMapData = rg.GetPassData<PbrPassData, CsmPassData>();
        auto* ddgiData = rg.GetPassData<PbrPassData, DDGIPassData>();
        auto* lightAssignmentData = rg.GetPassData<PbrPassData, LightAssignmentPassData>();

        auto& lightSystem = renderer.GetSystems().GetSystem<LightSystem>();
        passData->pointlights = lightSystem.GetPointLightBuffer();
        passData->depthTexture = deferredData->depthTexture;

        // Final texture
        {
            TextureDesc desc;
            desc.width = engine.GetGfxContext()->GetWidth();
            desc.height = engine.GetGfxContext()->GetHeight();
            desc.format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            desc.name = "FinalPbrTexture";
            desc.usage = TextureDesc::gpuOnly;
            desc.flag = static_cast<TextureDesc::ViewFlag>(TextureDesc::renderTarget | TextureDesc::shaderResource);
            passData->finalTexture = rg.CreateTransientTexture("FinalPbrTexture", desc);
        }

        rg.AddPass<PbrPassData>(
            "Pbr assembly pass",
            PassType::Graphics,
            [&renderer, deferredData, shadowMapData, ddgiData, lightAssignmentData, this](const PbrPassData& passData, CommandList& list) {
                PipelineStateSettings settings{};
                settings.shaderState.vertexShader = engine.GetShaderTracker()->GetOrCreateShader("Shaders/PbrVert.slang");
                settings.shaderState.fragShader = engine.GetShaderTracker()->GetOrCreateShader("Shaders/PbrFrag.slang");
                settings.depthStencilState.depthEnable = false;
                settings.rasterizerState.windingMode = WindingOrder::Clockwise;
                settings.renderTargetsFormat.push_back(passData.finalTexture->GetDesc().format);

                std::vector<Uniform> uniforms;

                Uniform rootConstantUni{0, 0, RootParams::RootResourceType::Constants, sizeof(PbrRootConstants)};
                rootConstantUni.visibility = D3D12_SHADER_VISIBILITY_PIXEL;
                uniforms.emplace_back(rootConstantUni);

                // Scene camera data
                Uniform sceneCameraUni{1, 0, RootParams::RootResourceType::ConstantBufferView};
                sceneCameraUni.visibility = D3D12_SHADER_VISIBILITY_PIXEL;
                uniforms.emplace_back(sceneCameraUni);

                Uniform pbrUni{2, 0, RootParams::RootResourceType::ConstantBufferView};
                pbrUni.visibility = D3D12_SHADER_VISIBILITY_PIXEL;
                uniforms.emplace_back(pbrUni);

                Uniform envUni{3, 0, RootParams::RootResourceType::ConstantBufferView};
                envUni.visibility = D3D12_SHADER_VISIBILITY_PIXEL;
                uniforms.emplace_back(envUni);

                Uniform shadowMapUni{4, 0, RootParams::RootResourceType::ConstantBufferView};
                shadowMapUni.visibility = D3D12_SHADER_VISIBILITY_PIXEL;
                uniforms.emplace_back(shadowMapUni);

                // Bindless resources
                Uniform BindlessHeap{0, 0, RootParams::RootResourceType::DescriptorTable};
                CD3DX12_DESCRIPTOR_RANGE srvRange{};
                srvRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
                              UINT_MAX,
                              0,
                              0,
                              D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE); // Flag for bindles
                CD3DX12_DESCRIPTOR_RANGE srvRange1{};
                srvRange1.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
                               UINT_MAX,
                               0,
                               1,
                               D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE); // Flag for cube maps
                BindlessHeap.ranges.emplace_back(srvRange);
                BindlessHeap.ranges.emplace_back(srvRange1);
                BindlessHeap.visibility = D3D12_SHADER_VISIBILITY_PIXEL;

                uniforms.emplace_back(BindlessHeap);

                Uniform sampler{0, 0, RootParams::RootResourceType::StaticSampler};
                sampler.visibility = D3D12_SHADER_VISIBILITY_PIXEL;
                sampler.samplerState.filter =
                    D3D12_FILTER_MIN_MAG_MIP_LINEAR; // D3D12_FILTER_MIN_MAG_MIP_LINEAR; //D3D12_FILTER_MIN_MAG_MIP_LINEAR
                sampler.samplerState.addressMode = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
                uniforms.emplace_back(sampler);

                Uniform shadowSampler{1, 0, RootParams::RootResourceType::StaticSampler};
                shadowSampler.visibility = D3D12_SHADER_VISIBILITY_PIXEL;
                shadowSampler.samplerState.filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
                shadowSampler.samplerState.addressMode = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
                shadowSampler.samplerState.comparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
                // shadowSampler.samplerState.borderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
                uniforms.emplace_back(shadowSampler);

                Uniform gbufferSampler{2, 0, RootParams::RootResourceType::StaticSampler};
                gbufferSampler.visibility = D3D12_SHADER_VISIBILITY_PIXEL;
                gbufferSampler.samplerState.filter = D3D12_FILTER_MIN_MAG_MIP_POINT;
                gbufferSampler.samplerState.addressMode = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
                uniforms.emplace_back(gbufferSampler);

                // DDGI probe irradiance structured buffer
                Uniform probeIrradianceUni{0, 2, RootParams::RootResourceType::ShaderResourceView};
                probeIrradianceUni.visibility = D3D12_SHADER_VISIBILITY_PIXEL;
                uniforms.emplace_back(probeIrradianceUni);

                // Point lights and the clusters that hold the light indices
                Uniform pointLightUni{0, 3, RootParams::RootResourceType::ShaderResourceView};
                pointLightUni.visibility = D3D12_SHADER_VISIBILITY_PIXEL;
                uniforms.emplace_back(pointLightUni);

                Uniform clusterUni{0, 4, RootParams::RootResourceType::ShaderResourceView};
                clusterUni.visibility = D3D12_SHADER_VISIBILITY_PIXEL;
                uniforms.emplace_back(clusterUni);

                auto& pipeline =
                    renderer.GetOrCreatePipeline("Pbr assembly pass", PipelineStateType::Graphics, settings, uniforms);

                EnvironmentData envData{};
                if (renderer.irradianceMap)
                {
                    envData.irradianceView = renderer.irradianceMap->GetSrv()->BindlessView();
                    envData.specularView = renderer.specularMap->GetSrv()->BindlessView();
                    envData.brdfView = renderer.brdfLut->GetSrv()->BindlessView();
                }

                auto& environmentData = m_environmentData.Get();
                environmentData->Allocate(&envData, sizeof(envData));

                list.SetPipelineState(pipeline);
                list.BeginRender(
                    {passData.finalTexture}, {ClearOperation::Store}, nullptr, DSClearOperation::Store);

                deferredData->albedoRoughnessTexture->Transition(list, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                deferredData->normalMetallicTexture->Transition(list, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                deferredData->emissiveTexture->Transition(list, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                deferredData->depthTexture->Transition(list, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                lightAssignmentData->clusterBuffer->Transition(list, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

                if (ddgiData->probeDataView != INVALID_HEAP_INDEX)
                {
                    ddgiData->iradianceTexture[ddgiData->frameParity]->Transition(list, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                    ddgiData->visibilityTexture[ddgiData->frameParity]->Transition(list, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
                }

                m_rc.albedoView = deferredData->albedoRoughnessTexture->GetSrv()->BindlessView();
                m_rc.normalView = deferredData->normalMetallicTexture->GetSrv()->BindlessView();
                m_rc.emissiveView = deferredData->emissiveTexture->GetSrv()->BindlessView();
                m_rc.depthView = deferredData->depthTexture->GetSrv()->BindlessView();
                m_rc.depthBias = shadowMapData->biasValue;
                m_rc.probeDataView = ddgiData->probeDataView;

                // Get shader resource view's from the shadowmap depth textures
                for (size_t cascade = 0; cascade < SHADOWMAP_CASCADES; cascade++)
                {
                    m_rc.shadowMapView[cascade] = shadowMapData->shadowMap[cascade]->GetSrv()->BindlessView();
                }

                list.SetRootConstant<PbrRootConstants>(0, m_rc);

                list.SetConstantBufferView(1, GetSceneDataAddress());
                list.SetConstantBufferView(2, m_pbrDataBuffer.Get().get());
                list.SetConstantBufferView(3, environmentData.get());
                list.SetConstantBufferView(4, shadowMapData->directLightBuffer.get());
                list.SetBindlessHeap(5);

                auto& probeSystem = renderer.GetSystems().GetSystem<ProbeSystem>();
                list.SetShaderResourceView(6, probeSystem.GetProbeIrradianceBuffer().get());
                list.SetShaderResourceView(7, passData.pointlights.get());
                list.SetShaderResourceView(8, lightAssignmentData->clusterBuffer.get());

                list.GetList()->DrawInstanced(3, 1, 0, 0);
                list.EndRender();
            });
    }
} // namespace Wild

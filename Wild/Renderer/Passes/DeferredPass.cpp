#include "Renderer/Passes/DeferredPass.hpp"
#include "Editor/SettingsUI.hpp"
#include "Renderer/Passes/GBufferPass.hpp"
#include "Renderer/Passes/GrassPass.hpp"
#include "Renderer/Passes/ProceduralTerrainPass.hpp"

#include "Renderer/Resources/LightTypes.hpp"
#include "Renderer/Resources/Model.hpp"

#include "Systems/FrustumCullingSystem.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <random>
#include <string>

namespace Wild
{
    DeferredPass::DeferredPass()
    {
        engine.GetSceneManager()->AddScene("Bistro", []() {
            auto ecs = engine.GetECS();
            auto entity = ecs->CreateEntity();
            ecs->AddComponent<SceneObject>(entity);
            auto& transform = ecs->AddComponent<Transform>(entity, glm::vec3(0, 0, 0), entity);
            ecs->AddComponent<Model>(entity, "Assets/Models/bistro/bistro/bistro.gltf", entity);
            transform.SetScale(glm::vec3(1, 1, 1));
            transform.SetPosition(glm::vec3(0, 1, 0));
            transform.SetRotation(glm::angleAxis(glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f)));
            transform.Name = "Bistro";
        });

        engine.GetSceneManager()->AddScene("Culling test", []() {
            auto ecs = engine.GetECS();
            const Camera& camera = engine.GetCamera();

            // The view matrix is still identity if the scene loads before the first camera update, which matches the default -Z
            // orientation
            const glm::mat4& view = camera.GetView();
            const glm::vec3 right = glm::normalize(glm::vec3(view[0][0], view[1][0], view[2][0]));
            const glm::vec3 up = glm::normalize(glm::vec3(view[0][1], view[1][1], view[2][1]));
            const glm::vec3 forward = -glm::normalize(glm::vec3(view[0][2], view[1][2], view[2][2]));

            const float fov = camera.GetFOV() > 0.0f ? camera.GetFOV() : glm::radians(60.0f);
            const float aspect = camera.GetAspect() > 0.0f ? camera.GetAspect() : 16.0f / 9.0f;
            const float tanHalfFov = std::tan(fov * 0.5f);

            // Slightly wider than the frustum so some dragons straddle the edges
            constexpr float spread = 1.2f;
            constexpr float minDistance = 5.0f;
            constexpr float maxDistance = 150.0f;
            constexpr size_t dragonCount = 5000;

            std::mt19937 rng(1337);
            std::uniform_real_distribution<float> unit(-1.0f, 1.0f);
            std::uniform_real_distribution<float> cubic(0.0f, 1.0f);
            std::uniform_real_distribution<float> yaw(0.0f, glm::radians(360.0f));

            for (size_t i = 0; i < dragonCount; i++)
            {
                // Cube-root distribution keeps the density even across the cone's volume instead of bunching up near the camera
                const float t = std::cbrt(cubic(rng));
                const float distance = minDistance + (maxDistance - minDistance) * t;
                const float halfHeight = tanHalfFov * distance * spread;
                const float halfWidth = halfHeight * aspect;

                const glm::vec3 position =
                    camera.GetPosition() + forward * distance + right * (unit(rng) * halfWidth) + up * (unit(rng) * halfHeight);

                auto entity = ecs->CreateEntity();
                ecs->AddComponent<SceneObject>(entity);
                auto& transform = ecs->AddComponent<Transform>(entity, glm::vec3(0, 0, 0), entity);
                ecs->AddComponent<Model>(entity, "Assets/Models/dragon/scene.gltf", entity);
                transform.SetScale(glm::vec3(100, 100, 100));
                transform.SetPosition(position);
                transform.SetRotation(glm::angleAxis(yaw(rng), glm::vec3(0.0f, 1.0f, 0.0f)));
                transform.Name = "Dragon " + std::to_string(i);
            }
        });

        engine.GetSceneManager()->AddScene("Sponza", []() {
            auto ecs = engine.GetECS();
            auto entity = ecs->CreateEntity();
            ecs->AddComponent<SceneObject>(entity);
            auto& transform = ecs->AddComponent<Transform>(entity, glm::vec3(0, 0, 0), entity);
            ecs->AddComponent<Model>(entity, "Assets/Models/Sponza/glTF/Sponza.gltf", entity);
            transform.SetScale(glm::vec3(1, 1, 1));
            transform.SetPosition(glm::vec3(0, 1, 0));
            // transform.SetRotation(glm::angleAxis(glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f)));
            transform.Name = "Sponza";
        });

        engine.GetSceneManager()->AddScene("Bazaar", []() {
            auto ecs = engine.GetECS();
            auto entity = ecs->CreateEntity();
            ecs->AddComponent<SceneObject>(entity);
            auto& transform = ecs->AddComponent<Transform>(entity, glm::vec3(0, 0, 0), entity);
            ecs->AddComponent<Model>(entity, "Assets/Models/bazaar/LV_Bazaar.gltf", entity);
            transform.SetScale(glm::vec3(1, 1, 1));
            transform.SetPosition(glm::vec3(0, 1, 0));
            // transform.SetRotation(glm::angleAxis(glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f)));
            transform.Name = "Bazaar";
        });

        engine.GetSceneManager()->AddScene("Demo city", []() {
            auto ecs = engine.GetECS();
            auto entity = ecs->CreateEntity();
            ecs->AddComponent<SceneObject>(entity);
            auto& transform = ecs->AddComponent<Transform>(entity, glm::vec3(0, 0, 0), entity);
            ecs->AddComponent<Model>(entity, "Assets/Models/Demo_City/Demo_City.gltf", entity);
            transform.SetScale(glm::vec3(1, 1, 1));
            transform.SetPosition(glm::vec3(0, 1, 0));
            // transform.SetRotation(glm::angleAxis(glm::radians(90.0f), glm::vec3(1.0f, 0.0f, 0.0f)));
            transform.Name = "Demo city";
        });

        engine.GetSceneManager()->LoadScene("Sponza");
    }

    void DeferredPass::Update(const float dt)
    {
        const bool meshShaderPathAvailable = MeshShaderCullingPass::IsSupported();
        const bool clusterDebugAvailable = SupportsClusterDebugView();

        engine.GetImGui()->SetRenderSettings("Geometry", 3, [this, meshShaderPathAvailable, clusterDebugAvailable]() {
            SettingsUI::BeginDisabled(!clusterDebugAvailable);
            SettingsUI::Checkbox("Mesh Cluster Debug View", &m_meshletDebugView);
            SettingsUI::EndDisabled();

            if (!clusterDebugAvailable)
            {
                SettingsUI::Note("This device builds no meshlets, there are no clusters to colour");
                return;
            }

            if (!meshShaderPathAvailable)
            {
                SettingsUI::Note("Mesh shaders unsupported, running the vertex path");
                return;
            }

            SettingsUI::Checkbox("Force Vertex Path", &m_forceVertexPath);

            SettingsUI::BeginDisabled(m_forceVertexPath);
            SettingsUI::Checkbox("Use Amplification Shader", &m_meshShaderCulling.UseAmplificationShader());

            SettingsUI::BeginDisabled(!m_meshShaderCulling.UseAmplificationShader());
            SettingsUI::Checkbox("Freeze Culling", &m_meshShaderCulling.FreezeCulling());
            SettingsUI::EndDisabled();
            SettingsUI::EndDisabled();
        });
    }

    bool DeferredPass::SupportsClusterDebugView() const
    {
        const auto& capabilities = engine.GetGfxContext()->GetCapabilities();
        return capabilities.SupportsMeshShaders() && capabilities.CheckResourceBindingSupport(ResourceBindingSupport::Tier3);
    }

    void DeferredPass::DeferredVertexPass(Renderer& renderer, RenderGraph& rg)
    {
        rg.AddPass<DeferredPassData>(
            "Deferred pass", PassType::Graphics, [&renderer, this](const DeferredPassData& passData, CommandList& list) {
                PipelineStateSettings settings{};
                settings.shaderState.vertexShader = engine.GetShaderTracker()->GetOrCreateShader("Shaders/DeferredVert.slang");
                settings.shaderState.fragShader = engine.GetShaderTracker()->GetOrCreateShader("Shaders/DeferredFrag.slang");
                settings.depthStencilState.depthEnable = true;

                // Setting up the input layout
                settings.shaderState.inputLayout.emplace_back(
                    InputElement("POSITION", DXGI_FORMAT_R32G32B32_FLOAT, offsetof(Vertex, position)));
                settings.shaderState.inputLayout.emplace_back(
                    InputElement("COLOR", DXGI_FORMAT_R32G32B32_FLOAT, offsetof(Vertex, color)));
                settings.shaderState.inputLayout.emplace_back(
                    InputElement("NORMAL", DXGI_FORMAT_R32G32B32_FLOAT, offsetof(Vertex, normal)));
                settings.shaderState.inputLayout.emplace_back(
                    InputElement("TEXCOORD", DXGI_FORMAT_R32G32_FLOAT, offsetof(Vertex, uv)));
                settings.shaderState.inputLayout.emplace_back(
                    InputElement("TANGENT", DXGI_FORMAT_R32G32B32A32_FLOAT, offsetof(Vertex, tangent)));

                settings.renderTargetsFormat.push_back(DXGI_FORMAT_R8G8B8A8_UNORM);     // Albedo
                settings.renderTargetsFormat.push_back(DXGI_FORMAT_R16G16B16A16_UNORM); // Normal
                settings.renderTargetsFormat.push_back(DXGI_FORMAT_R8G8B8A8_UNORM);     // Emissive

                std::vector<Uniform> uniforms;
                Uniform rootConstant{0, 0, RootParams::RootResourceType::Constants, sizeof(DeferredRootConstants)};
                uniforms.emplace_back(rootConstant);

                Uniform bindlessUni{0, 0, RootParams::RootResourceType::DescriptorTable};
                CD3DX12_DESCRIPTOR_RANGE srvRange{};
                srvRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
                              UINT_MAX,
                              0,
                              0,
                              D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE); // Flag for bindles
                bindlessUni.ranges.emplace_back(srvRange);
                bindlessUni.visibility = D3D12_SHADER_VISIBILITY_PIXEL;

                uniforms.emplace_back(bindlessUni);

                Uniform sceneCameraUni{1, 0, RootParams::RootResourceType::ConstantBufferView};
                sceneCameraUni.visibility = D3D12_SHADER_VISIBILITY_VERTEX;
                uniforms.emplace_back(sceneCameraUni);

                Uniform staticSampler{0, 0, RootParams::RootResourceType::StaticSampler};
                uniforms.emplace_back(staticSampler);

                auto& pipeline = renderer.GetOrCreatePipeline("Deferred pass", PipelineStateType::Graphics, settings, uniforms);

                // Rendering
                auto ecs = engine.GetECS();

                const bool clusterDebug = m_meshletDebugView && SupportsClusterDebugView();

                // Cull against the same view projection the vertex shader reads from the scene data buffer
                const auto& visibleEntities =
                    renderer.GetSystems().GetSystem<FrustumCullingSystem>().CullMeshComponents(GetSceneData().viewProjection);

                list.SetPipelineState(pipeline);
                list.BeginRender({passData.albedoRoughnessTexture, passData.normalMetallicTexture, passData.emissiveTexture},
                                 {ClearOperation::Store, ClearOperation::Store, ClearOperation::Store},
                                 {passData.depthTexture},
                                 DSClearOperation::Store);

                list.SetConstantBufferView(2, GetSceneDataAddress());

                auto& registry = ecs->GetRegistry();
                for (const Entity entity : visibleEntities)
                {
                    auto [trans, meshComponent] = registry.get<Transform, MeshComponent>(entity);
                    auto& mesh = *meshComponent.mesh;

                    m_rc = DeferredRootConstants{};

                    m_rc.model = trans.GetWorldMatrix();
                    m_rc.invTransposeModel = glm::transpose(glm::inverse(glm::mat3(trans.GetWorldMatrix())));

                    auto material = mesh.GetMaterial();
                    if (material.m_albedo) m_rc.albedoView = material.m_albedo->GetSrv()->BindlessView();

                    if (material.m_normal) m_rc.normalView = material.m_normal->GetSrv()->BindlessView();

                    if (material.m_roughnessMetallic)
                        m_rc.roughnessMetallicView = material.m_roughnessMetallic->GetSrv()->BindlessView();

                    if (material.m_emissive) m_rc.emissiveView = material.m_emissive->GetSrv()->BindlessView();
                    m_rc.baseColor = material.baseColor;

                    if (clusterDebug && mesh.GetMeshlets())
                    {
                        const auto& meshlets = mesh.GetMeshlets()->GetMeshletData();
                        if (meshlets.vertexMeshletIdBuffer)
                        {
                            meshlets.vertexMeshletIdBuffer->Transition(list, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
                            m_rc.vertexMeshletIdBufferView = meshlets.vertexMeshletIdBuffer->GetSRView()->View();
                            m_rc.meshletDebugView = 1u;
                        }
                    }

                    list.SetRootConstant<DeferredRootConstants>(0, m_rc);

                    list.SetBindlessHeap(1);

                    list.GetList()->IASetVertexBuffers(0, 1, &mesh.GetVertexBuffer()->GetVBView()->View());

                    if (mesh.HasIndexBuffer())
                    {
                        list.GetList()->IASetIndexBuffer(&mesh.GetIndexBuffer()->GetIBView()->View());
                        list.GetList()->DrawIndexedInstanced(mesh.GetDrawCount(), 1, 0, 0, 0);
                    }
                    else
                    {
                        list.GetList()->DrawInstanced(mesh.GetDrawCount(), 1, 0, 0);
                    }
                }

                list.EndRender();
            });
    }

    void DeferredPass::Add(Renderer& renderer, RenderGraph& rg)
    {
        const bool meshShaderPath = MeshShaderCullingPass::IsSupported() && !m_forceVertexPath;

        // Passes execute in the order their data is allocated, so the early pass and HZB build are allocated first
        if (meshShaderPath)
        {
            m_meshShaderCulling.SetMeshletDebugView(m_meshletDebugView && SupportsClusterDebugView());
            m_meshShaderCulling.AddPrePasses(renderer, rg);
        }

        auto* passData = rg.AllocatePassData<DeferredPassData>();
        auto* gBufferData = rg.GetPassData<DeferredPassData, GBufferPassData>();
        rg.AddDependency<DeferredPassData, DrawTerrainPassData>();
        rg.AddDependency<DeferredPassData, RenderGrassData>();

        passData->albedoRoughnessTexture = gBufferData->albedoRoughnessTexture;
        passData->normalMetallicTexture = gBufferData->normalMetallicTexture;
        passData->emissiveTexture = gBufferData->emissiveTexture;
        passData->depthTexture = gBufferData->depthTexture;

        if (meshShaderPath)
            m_meshShaderCulling.AddGeometryPass(renderer, rg);
        else
            DeferredVertexPass(renderer, rg);
    }
} // namespace Wild

#include "Renderer/Renderer.hpp"
#include "Renderer/Resources/Model.hpp"
#include "Renderer/TexturePreview.hpp"

#include "Renderer/RenderGraph/TransientResourceCache.hpp"

#include "Renderer/Passes/CascadedShadowPass.hpp"
#include "Renderer/Passes/DDGIPass.hpp"
#include "Renderer/Passes/DebugLinePass.hpp"
#include "Renderer/Passes/DeferredPass.hpp"
#include "Renderer/Passes/GBufferPass.hpp"
#include "Renderer/Passes/GrassPass.hpp"
#include "Renderer/Passes/OceanPass.hpp"
#include "Renderer/Passes/PbrPass.hpp"
#include "Renderer/Passes/PostProcessPass.hpp"
#include "Renderer/Passes/ProbeDebugPass.hpp"
#include "Renderer/Passes/ProceduralTerrainPass.hpp"
#include "Renderer/Passes/SkyboxPass.hpp"
#include "Systems/FrustumCullingSystem.hpp"
#include "Systems/GrassManager.hpp"
#include "Systems/LightSystem.hpp"
#include "Systems/ProbeSystem.hpp"

#include "Core/Camera.hpp"

#include "Tools/Log.hpp"

namespace Wild
{
    Renderer::Renderer()
    {
        auto gfxContext = engine.GetGfxContext();

        m_resourceCache = std::make_shared<TransientResourceCache>();
        m_texturePreview = std::make_unique<TexturePreview>();
        m_sceneData = std::make_unique<SceneDataBuffer>();

        m_systemManager.AddSystem<ProbeSystem>(glm::ivec3(24, 12, 24), 4u, 1.0f, 2u);
        m_systemManager.AddSystem<LightSystem>();
        m_systemManager.AddSystem<FrustumCullingSystem>();

        m_renderFeatures.emplace_back(std::make_unique<DDGIPass>());
        m_renderFeatures.emplace_back(std::make_unique<CascadedShadowPass>());
        m_renderFeatures.emplace_back(std::make_unique<GBufferPass>());
        m_renderFeatures.emplace_back(std::make_unique<ProceduralTerrainPass>());
        m_renderFeatures.emplace_back(std::make_unique<GrassPass>());
        m_renderFeatures.emplace_back(std::make_unique<DeferredPass>());
        m_renderFeatures.emplace_back(std::make_unique<PbrPass>());
        m_renderFeatures.emplace_back(std::make_unique<OceanPass>());
        m_renderFeatures.emplace_back(std::make_unique<SkyboxPass>("Assets/Textures/Skybox/the_sky_is_on_fire_4k.hdr"));

        m_renderFeatures.emplace_back(std::make_unique<PostProcessPass>());
        m_renderFeatures.emplace_back(std::make_unique<DebugLinePass>());
        m_renderFeatures.emplace_back(std::make_unique<ProbeDebugPass>());

        auto ecs = engine.GetECS();

        {
            auto entity = ecs->CreateEntity();
            auto& transform = ecs->AddComponent<Transform>(entity, glm::vec3(0, 0, 0), entity);
            auto& light = ecs->AddComponent<DirectionalLight>(entity);

            transform.Name = "Directional Light";

            light.direction = glm::vec4(0.64f, -0.76f, 0.13f, 2.0f);

            light.colorIntensity = glm::vec4(glm::vec3(1.0f, 0.854f, 0.67f), 1.9f);
        }
    }

    Renderer::~Renderer() {}

    void Renderer::Update(const float dt) {}

    void Renderer::Render(CommandList& list, float deltaTime)
    {
        auto gfxContext = engine.GetGfxContext();

        // Written first so every Update and pass of this frame sees the same camera data
        if (!m_sceneData->Update(SceneCameraData::FromCamera(engine.GetCamera()), gfxContext->GetBackBufferIndex())) return;

        m_systemManager.GetSystem<LightSystem>().Update(deltaTime);

        for (auto& feature : m_renderFeatures)
        {
            feature->Update(deltaTime);
        }

        if (gfxContext->GetCapabilities().SupportsRayTracing()) { engine.GetAccelerationStructureManager()->UpdateTLAS(); }

        RenderGraph rg = RenderGraph(*m_resourceCache);

        for (auto& feature : m_renderFeatures)
        {
            feature->Add(*this, rg);
        }

        rg.Compile();
        rg.Execute();

        // Editor previews, after Execute so every texture holds its final contents of this frame
        m_texturePreview->Render(list, *this, *m_resourceCache);

        if (compositeOverride)
        {
            compositeTexture = compositeOverride;
            compositeOverride = nullptr;
        }

        if (!compositeTexture) return;

        // Copy final image over
        PipelineStateSettings settings{};
        settings.shaderState.vertexShader = engine.GetShaderTracker()->GetOrCreateShader("Shaders/VertCopyRT.slang");
        settings.shaderState.fragShader = engine.GetShaderTracker()->GetOrCreateShader("Shaders/FragCopyRT.slang");
        settings.depthStencilState.depthEnable = false;
        settings.rasterizerState.windingMode = WindingOrder::Clockwise;
        settings.renderTargetsFormat.push_back(compositeTexture->GetDesc().format);

        std::vector<Uniform> uniforms;

        {
            Uniform uni{0, 0, RootParams::RootResourceType::DescriptorTable};

            CD3DX12_DESCRIPTOR_RANGE srvRange{};
            srvRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0);
            uni.ranges.emplace_back(srvRange);

            uniforms.emplace_back(uni);
        }

        {
            Uniform uni{0, 0, RootParams::RootResourceType::StaticSampler};
            uniforms.emplace_back(uni);
        }

        auto& pipeline = GetOrCreatePipeline("Copy pass", PipelineStateType::Graphics, settings, uniforms);

        compositeTexture->Transition(list, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);

        list.SetPipelineState(pipeline);
        list.BeginRender({gfxContext->GetRenderTarget().get()}, {ClearOperation::Store}, nullptr, DSClearOperation::Store);
        list.GetList()->SetGraphicsRootDescriptorTable(0, compositeTexture->GetSrv()->GetGpuHandle());
        list.GetList()->DrawInstanced(3, 1, 0, 0);
        list.EndRender();
    }

    void Renderer::AddLine(const glm::vec3& a, const glm::vec3& b, const glm::vec3& color)
    {
        DebugLinePass* lineRenderer = GetRenderFeature<DebugLinePass>();
        if (lineRenderer) lineRenderer->AddLine(a, b, color);
    }

    void Renderer::AddAABB(const glm::vec3& min, const glm::vec3& max, const glm::vec3& color)
    {
        DebugLinePass* lineRenderer = GetRenderFeature<DebugLinePass>();
        if (lineRenderer) lineRenderer->AddAABB(min, max, color);
    }

    void Renderer::CacheIBLTextures()
    {
        if (!m_texturesCached)
        {
            // Check if texture is loaded to not copy it over unnecessarily
            // Load IBL texture to disk
            if (!irradianceMap->IsLoaded()) irradianceMap->CopyToDisk("Assets/Textures/IBL/Irradiance/");

            if (!specularMap->IsLoaded()) specularMap->CopyToDisk("Assets/Textures/IBL/Specular/");

            m_texturesCached = true;
        }
    }

    bool Renderer::HasPipelineInCache(const std::string& key)
    {
        // Count return 1 if a key is availiable
        return m_pipelineCache.find(key) != m_pipelineCache.end();
    }

    std::shared_ptr<PipelineState> Renderer::GetOrCreatePipeline(const std::string& key, PipelineStateType Type,
                                                                 PipelineStateSettings& settings,
                                                                 const std::vector<Uniform>& uniforms)
    {
        if (HasPipelineInCache(key)) return m_pipelineCache.at(key);

        settings.pipelineName = key;

        // If the unordered map doesn't contain a pipeline at hash value create a new one
        auto it = m_pipelineCache.emplace(key, std::make_shared<PipelineState>(Type, settings, uniforms)).first;

        // It contains an std::pair of hash key and pipeline state
        return it->second;
    }

    std::shared_ptr<PipelineState> Renderer::GetPipeline(const std::string& key)
    {
        if (m_pipelineCache.find(key) != m_pipelineCache.end()) { return m_pipelineCache.at(key); }
        else
        {
            WD_WARN("Invalid pipeline found of type key: &s", key.c_str());
        }

        return nullptr;
    }

    void Renderer::FlushResources()
    {
        if (m_resourceCache) m_resourceCache->Flush();
    }

    /// Render Feature
    const SceneCameraData& RenderFeature::GetSceneData() const { return engine.GetRenderer()->GetSceneData(); }

    D3D12_GPU_VIRTUAL_ADDRESS RenderFeature::GetSceneDataAddress() const { return engine.GetRenderer()->GetSceneDataAddress(); }
} // namespace Wild

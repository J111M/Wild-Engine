#include "Renderer/Passes/OceanPass.hpp"
#include "Editor/SettingsUI.hpp"
#include "Renderer/Passes/PbrPass.hpp"

#include "Renderer/Resources/Mesh.hpp"

#include <random>

namespace Wild
{
    void OceanPass::CreateResources()
    {
        // Generate the Gaussian noise
        std::mt19937 rng(0);
        std::uniform_real_distribution<float> dist(0.0f, 1.0f);

        std::vector<ComplexValue> val(OCEAN_SIZE * OCEAN_SIZE);

        for (uint32_t i = 0; i < OCEAN_SIZE * OCEAN_SIZE; ++i)
        {
            auto [re, im] = BoxMuller(dist(rng), dist(rng));
            val[i] = {re, im};
        }

        {
            BufferDesc desc{};
            desc.size = static_cast<uint64_t>(sizeof(ComplexValue)) * val.size();
            desc.stride = sizeof(ComplexValue);
            desc.usage = BufferUsage::ShaderWrite;
            desc.access = MemoryAccess::GpuOnly;
            m_gaussianDistribution = std::make_unique<GPUBuffer>(desc);
            m_gaussianDistribution->UploadToGPU(val.data());
        }

        {
            BufferDesc desc{};
            desc.size = sizeof(OceanRenderData);
            desc.usage = BufferUsage::Constant;
            desc.access = MemoryAccess::CpuToGpu;
            for (auto& buffer : m_oceanRenderDataBuffer)
                buffer = std::make_unique<GPUBuffer>(desc);
        }

        GenerateOceanPlane(64);

        m_oceanChunkSystem = std::make_unique<OceanChunkSystem>(63.80f, 17, -9);

        // The spectrum textures were dropped by the render graph while the pass was off
        m_recomputeInitialSpectrum = true;
        m_hasResources = true;
    }

    void OceanPass::ReleaseResources()
    {
        m_oceanChunkSystem.reset();
        m_gaussianDistribution.reset();

        for (auto& buffer : m_oceanRenderDataBuffer)
            buffer.reset();

        for (uint32_t i = 0; i < MAX_OCEAN_LOD; i++)
        {
            m_oceanVertices[i].reset();
            m_oceanIndices[i].reset();
        }

        m_hasResources = false;
    }

    void OceanPass::Add(Renderer& renderer, RenderGraph& rg)
    {
        if (!m_oceanPassEnabled) return;

        CalculateIntitialSpectrum(renderer, rg);
        ConjugateSpectrumPass(renderer, rg);
        UpdateSpectrum(renderer, rg);
        FastFourierPass(renderer, rg);
        AssembleOceanPass(renderer, rg);
        FoamFilterPass(renderer, rg);

        AddDrawOceanPass(renderer, rg);
    }

    void OceanPass::Update(const float dt)
    {
        engine.GetImGui()->SetRenderSettings("Ocean", 6, [this]() {
            SettingsUI::Checkbox("Enable Ocean", &m_oceanPassEnabled);

            SettingsUI::BeginDisabled(!m_oceanPassEnabled);
            SettingsUI::Checkbox("Enable Frustum Culling", &m_frustumCullingEnabled);

            if (SettingsUI::BeginGroup("Spectrum Settings", false))
            {
                for (size_t i = 0; i < 2; i++)
                {
                    const std::string spectrumName = "Spectrum " + std::to_string(i);
                    if (!SettingsUI::BeginGroup(spectrumName.c_str())) continue;

                    auto& spectrum = m_initialSpectrumRC.m_spectrumSettings[i];
                    SettingsUI::SliderFloat("Scale", &spectrum.scale, 0.0f, 500.0f);
                    SettingsUI::SliderFloat("Angle", &spectrum.angle, -3.14159f, 3.14159f);
                    SettingsUI::SliderFloat("Spread Blend", &spectrum.spreadBlend, 0.0f, 1.0f);
                    SettingsUI::SliderFloat("Swell", &spectrum.swell, 0.01f, 1.0f);
                    SettingsUI::SliderFloat("Gamma", &spectrum.gamma, 0.0f, 10.0f);
                    SettingsUI::SliderFloat("Short Waves Fade", &spectrum.shortWavesFade, 0.0f, 1.0f);
                    SettingsUI::SliderFloat("Alpha", &spectrum.alpha, 0.0f, 0.5f);
                    SettingsUI::SliderFloat("Wind Speed", &m_windSpeed[i], 0.0f, 50.0f);
                    SettingsUI::SliderFloat("Fetch", &m_fetch[i], 1000.0f, 1000000.0f);
                    SettingsUI::SliderFloat("Peak Omega", &spectrum.peakOmega, 0.0f, 10.0f);
                    SettingsUI::EndGroup();
                }
                SettingsUI::EndGroup();
            }

            SettingsUI::Checkbox("Recompute Initial Spectrum", &m_alwaysRecomputeSpectrum);

            if (SettingsUI::BeginGroup("Foam Settings", false))
            {
                SettingsUI::SliderFloat("Foam Bias", &m_assembleRC.foamBias, 1.4f, 1.6f);
                SettingsUI::SliderFloat("Foam Decay Rate", &m_assembleRC.foamDecayRate, 0.0f, 5.0f);
                SettingsUI::SliderFloat("Foam Threshold", &m_assembleRC.foamThreshold, 0.0f, 1.0f);
                SettingsUI::SliderFloat("Foam Add", &m_assembleRC.foamAdd, 0.0f, 2.0f);
                SettingsUI::SliderFloat("Choppiness", &m_assembleRC.lambdaBias, 0.0f, 2.0f);
                SettingsUI::EndGroup();
            }

            if (SettingsUI::BeginGroup("Water Settings", false))
            {
                SettingsUI::SliderFloat("Normal Scalar", &m_oceanRenderData.normalScalar, 0.0f, 30.0f);
                SettingsUI::SliderFloat("Reflection Scalar", &m_oceanRenderData.reflectionScalar, 0.0f, 1.0f);
                SettingsUI::SliderFloat("Wave Height Scalar", &m_oceanRenderData.waveHeightScalar, 0.0f, 5.0f);
                SettingsUI::SliderFloat("Air Bubble Density", &m_oceanRenderData.airBubbleDensity, 0.0f, 5.0f);
                SettingsUI::EndGroup();
            }

            if (SettingsUI::BeginGroup("Color Settings", false))
            {
                SettingsUI::ColorEdit4("Water Scatter Color", &m_oceanRenderData.waterScatterColor[0]);
                SettingsUI::ColorEdit4("Air Bubbles Color", &m_oceanRenderData.oceanColor[0]);
                SettingsUI::ColorEdit4("Foam Color", &m_oceanRenderData.foamColor[0]);
                SettingsUI::EndGroup();
            }

            if (SettingsUI::BeginGroup("Scatter Settings", false))
            {
                SettingsUI::SliderFloat("Peak Scatter Strength", &m_oceanRenderData.peakScatterStrength, 0.0f, 5.0f);
                SettingsUI::SliderFloat("Scatter Strength", &m_oceanRenderData.scatterStrength, 0.0f, 5.0f);
                SettingsUI::SliderFloat("Scatter Shadow Strength", &m_oceanRenderData.scatterShadowStrength, 0.0f, 5.0f);
                SettingsUI::EndGroup();
            }

            SettingsUI::SliderFloat("Ocean Depth", &m_initialSpectrumRC.oceanDepth, 0.0f, 100.0f);

            for (size_t i = 0; i < 4; i++)
            {
                const std::string name = "Length Scale " + std::to_string(i);
                if (SettingsUI::SliderFloat(name.c_str(), &m_lenghtScales[i], 1.0f, 1024.0f, "%.1f"))
                {
                    m_recomputeInitialSpectrum = true;
                }
            }
            SettingsUI::EndDisabled();
        });

        // Deleting the chunk system in the Outliner turns the pass off
        if (m_hasResources && !m_oceanChunkSystem->IsValid()) m_oceanPassEnabled = false;

        if (m_oceanPassEnabled && !m_hasResources) CreateResources();
        if (!m_oceanPassEnabled && m_hasResources) ReleaseResources();
        if (!m_oceanPassEnabled) return;

        if (m_alwaysRecomputeSpectrum) m_recomputeInitialSpectrum = true;

        m_initialSpectrumRC.m_spectrumSettings[1].scale = 0.0f;

        for (size_t i = 0; i < 4; i++)
        {
            m_oceanRenderData.uvScalars[i] = m_lenghtScales[i];
        }

        m_updateSpectrumRC.time += 1.0 * dt;

        auto ecs = engine.GetECS();
        auto view = ecs->View<DirectionalLight>();
        for (auto entity : view)
        {
            auto& directionalLight = ecs->GetComponent<DirectionalLight>(entity);

            m_oceanRenderData.depth = m_initialSpectrumRC.oceanDepth;
            m_oceanRenderData.sunIrradiance = directionalLight.colorIntensity;
            m_oceanRC.lightDirectionIntensity = glm::vec4(directionalLight.direction, directionalLight.colorIntensity.a);
            break;
        }

        m_oceanRenderDataBuffer.Get()->Allocate(&m_oceanRenderData, sizeof(m_oceanRenderData));
    }

    void OceanPass::CalculateIntitialSpectrum(Renderer& renderer, RenderGraph& rg)
    {
        auto* passData = rg.AllocatePassData<InitialSpectrumPassData>();

        if (OCEAN_CASCADES > 4) { WD_FATAL("Engine does not support more than 4 ocean cascades."); }

        TextureDesc desc;
        desc.width = OCEAN_SIZE;
        desc.height = OCEAN_SIZE;
        desc.depthOrArray = OCEAN_CASCADES;
        desc.format = DXGI_FORMAT_R16G16B16A16_FLOAT;
        desc.type = TextureType::TEXTURE_3D;
        desc.name = "InitialSpectrumTexture";
        desc.usage = TextureDesc::gpuOnly;
        desc.flag = static_cast<TextureDesc::ViewFlag>(TextureDesc::readWrite | TextureDesc::shaderResource);
        desc.shouldStayInCache = true;
        passData->initialSpectrumTexture = rg.CreateTransientTexture("InitialSpectrumTexture", desc);

        rg.AddPass<InitialSpectrumPassData>(
            "Initial spectrum ocean pass",
            PassType::Compute,
            [&renderer, desc, this](InitialSpectrumPassData& passData, CommandList& list) {
                if (m_recomputeInitialSpectrum)
                {
                    m_gaussianDistribution->Transition(list, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

                    PipelineStateSettings settings{};
                    settings.shaderState.computeShader =
                        engine.GetShaderTracker()->GetOrCreateShader("Shaders/Ocean/InitialSpectrum.slang");

                    std::vector<Uniform> uniforms;

                    Uniform rootConstant{0, 0, RootParams::RootResourceType::Constants, sizeof(InitialSpectrumRootConstants)};
                    uniforms.emplace_back(rootConstant);

                    Uniform gaussianNumbers{0, 0, RootParams::RootResourceType::ShaderResourceView};
                    uniforms.emplace_back(gaussianNumbers);

                    Uniform initialSpectrumUAV{0, 0, RootParams::RootResourceType::DescriptorTable};
                    CD3DX12_DESCRIPTOR_RANGE uavRange{};
                    uavRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE);
                    initialSpectrumUAV.ranges.emplace_back(uavRange);
                    uniforms.emplace_back(initialSpectrumUAV);

                    //// 2 spectrum settings
                    // for (size_t i = 0; i < 2; i++)
                    //{
                    //     m_initialSpectrumRC.m_spectrumSettings[i].alpha =
                    //         0.076f * glm::pow(GRAVITY * m_fetch[i] / m_windSpeed[i] / m_windSpeed[i], -0.22f);

                    //    float fetch = GRAVITY * m_fetch[i] / (m_windSpeed[i] * m_windSpeed[i]);
                    //    m_initialSpectrumRC.m_spectrumSettings[i].peakOmega =
                    //        22.0f * (GRAVITY / m_windSpeed[i]) * pow(fetch, -0.33f);
                    //}

                    float fetch = GRAVITY * m_fetch[0] / (m_windSpeed[0] * m_windSpeed[0]);

                    m_initialSpectrumRC.m_spectrumSettings[0].peakOmega = 22.0f * (GRAVITY * GRAVITY) / (m_windSpeed[0] * fetch);

                    for (size_t i = 0; i < 4; i++)
                    {
                        m_initialSpectrumRC.lengthScale[i] = m_lenghtScales[i];
                    }

                    auto& pipeline = renderer.GetOrCreatePipeline(
                        "Initial spectrum ocean pass", PipelineStateType::Compute, settings, uniforms);
                    list.SetPipelineState(pipeline);
                    list.BeginRender();

                    list.SetRootConstant<InitialSpectrumRootConstants>(0, m_initialSpectrumRC);
                    list.SetShaderResourceView(1, m_gaussianDistribution.get());
                    list.SetUnorderedAccessView(2, passData.initialSpectrumTexture);

                    list.GetList()->Dispatch(desc.width / 8, desc.height / 8, 1);

                    list.EndRender();

                    D3D12_RESOURCE_BARRIER uavBarrier = {};
                    uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                    uavBarrier.UAV.pResource = passData.initialSpectrumTexture->GetResource();

                    list.GetList()->ResourceBarrier(1, &uavBarrier);
                }
            });
    }

    void OceanPass::ConjugateSpectrumPass(Renderer& renderer, RenderGraph& rg)
    {
        auto* passData = rg.AllocatePassData<ConjugatePassData>();
        auto* initialSpectrumData = rg.GetPassData<ConjugatePassData, InitialSpectrumPassData>();

        passData->conjugatedTexture = initialSpectrumData->initialSpectrumTexture;

        rg.AddPass<ConjugatePassData>(
            "Conjugate spectrum ocean pass",
            PassType::Compute,
            [&renderer, this](ConjugatePassData& passData, CommandList& list) {
                if (m_recomputeInitialSpectrum)
                {
                    PipelineStateSettings settings{};
                    settings.shaderState.computeShader =
                        engine.GetShaderTracker()->GetOrCreateShader("Shaders/Ocean/ConjugateSpectrum.slang");

                    std::vector<Uniform> uniforms;

                    Uniform rootConstant{0, 0, RootParams::RootResourceType::Constants, sizeof(InitialSpectrumRootConstants)};
                    uniforms.emplace_back(rootConstant);

                    Uniform conjugateSpectrumUAV{0, 0, RootParams::RootResourceType::DescriptorTable};
                    CD3DX12_DESCRIPTOR_RANGE uavRange{};
                    uavRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE);
                    conjugateSpectrumUAV.ranges.emplace_back(uavRange);
                    uniforms.emplace_back(conjugateSpectrumUAV);

                    auto& pipeline = renderer.GetOrCreatePipeline(
                        "Conjugate spectrum ocean pass", PipelineStateType::Compute, settings, uniforms);
                    list.SetPipelineState(pipeline);
                    list.BeginRender();

                    list.SetRootConstant<InitialSpectrumRootConstants>(0, m_initialSpectrumRC);
                    list.SetUnorderedAccessView(1, passData.conjugatedTexture);

                    list.GetList()->Dispatch(OCEAN_SIZE / 8, OCEAN_SIZE / 8, 1);

                    list.EndRender();

                    passData.conjugatedTexture->Transition(list, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

                    m_recomputeInitialSpectrum = false;
                }
            });
    }

    void OceanPass::UpdateSpectrum(Renderer& renderer, RenderGraph& rg)
    {
        auto* passData = rg.AllocatePassData<UpdateSpectrumPassData>();
        auto* conjugateSpectrumData = rg.GetPassData<UpdateSpectrumPassData, ConjugatePassData>();

        {
            TextureDesc desc;
            desc.width = OCEAN_SIZE;
            desc.height = OCEAN_SIZE;
            desc.depthOrArray = OCEAN_CASCADES * 2;
            desc.format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            desc.type = TextureType::TEXTURE_3D;
            desc.name = "Spectrum Texture";
            desc.usage = TextureDesc::gpuOnly;
            desc.flag = static_cast<TextureDesc::ViewFlag>(TextureDesc::readWrite | TextureDesc::shaderResource);
            desc.shouldStayInCache = true;
            passData->spectrumTexture = rg.CreateTransientTexture("Spectrum Texture", desc);
        }

        rg.AddPass<UpdateSpectrumPassData>(
            "Update spectrum ocean pass",
            PassType::Compute,
            [&renderer, conjugateSpectrumData, this](UpdateSpectrumPassData& passData, CommandList& list) {
                PipelineStateSettings settings{};
                settings.shaderState.computeShader =
                    engine.GetShaderTracker()->GetOrCreateShader("Shaders/Ocean/UpdateSpectrum.slang");

                std::vector<Uniform> uniforms;

                Uniform rootConstant{0, 0, RootParams::RootResourceType::Constants, sizeof(UpdateSpectrumRootConstants)};
                uniforms.emplace_back(rootConstant);

                {
                    Uniform uni{0, 0, RootParams::RootResourceType::DescriptorTable};
                    CD3DX12_DESCRIPTOR_RANGE srvRange{};
                    srvRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
                                  UINT_MAX,
                                  0,
                                  0,
                                  D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE); // Flag for bindles
                    uni.ranges.emplace_back(srvRange);
                    uniforms.emplace_back(uni);
                }

                {
                    Uniform displacementUAV{0, 0, RootParams::RootResourceType::DescriptorTable};
                    CD3DX12_DESCRIPTOR_RANGE uavRange{};
                    uavRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE);
                    displacementUAV.ranges.emplace_back(uavRange);
                    uniforms.emplace_back(displacementUAV);
                }

                auto& pipeline =
                    renderer.GetOrCreatePipeline("Update spectrum ocean pass", PipelineStateType::Compute, settings, uniforms);
                list.SetPipelineState(pipeline);
                list.BeginRender();

                m_updateSpectrumRC.h0TextureView = conjugateSpectrumData->conjugatedTexture->GetSrv()->BindlessView();

                // Update length scales
                for (size_t i = 0; i < 4; i++)
                {
                    m_updateSpectrumRC.lengthScale[i] = m_lenghtScales[i];
                }

                list.SetRootConstant<UpdateSpectrumRootConstants>(0, m_updateSpectrumRC);
                list.SetBindlessHeap(1);
                list.SetUnorderedAccessView(2, passData.spectrumTexture);

                list.GetList()->Dispatch(OCEAN_SIZE / 8, OCEAN_SIZE / 8, 1);

                list.EndRender();

                D3D12_RESOURCE_BARRIER uavBarrier = {};
                uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                uavBarrier.UAV.pResource = passData.spectrumTexture->GetResource();

                list.GetList()->ResourceBarrier(1, &uavBarrier);
            });
    }

    void OceanPass::FastFourierPass(Renderer& renderer, RenderGraph& rg)
    {
        auto* passData = rg.AllocatePassData<IFFTPassData>();
        auto* spectrumData = rg.GetPassData<IFFTPassData, UpdateSpectrumPassData>();

        passData->fourierTarget = spectrumData->spectrumTexture;

        rg.AddPass<IFFTPassData>(
            "Inverse FFT ocean pass",
            PassType::Compute,
            [&renderer, spectrumData, this](IFFTPassData& passData, CommandList& list) {
                PipelineStateSettings settings{};
                settings.shaderState.computeShader =
                    engine.GetShaderTracker()->GetOrCreateShader("Shaders/Ocean/InverseFFT.slang");

                std::vector<Uniform> uniforms;

                Uniform rootConstant{0, 0, RootParams::RootResourceType::Constants, sizeof(IFFTRootConstants)};
                uniforms.emplace_back(rootConstant);

                {
                    Uniform uni{0, 0, RootParams::RootResourceType::DescriptorTable};
                    CD3DX12_DESCRIPTOR_RANGE srvRange{};
                    srvRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
                                  UINT_MAX,
                                  0,
                                  0,
                                  D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE); // Flag for bindles
                    uni.ranges.emplace_back(srvRange);
                    uniforms.emplace_back(uni);
                }

                {
                    Uniform fourierTargetUAV{0, 0, RootParams::RootResourceType::DescriptorTable};
                    CD3DX12_DESCRIPTOR_RANGE uavRange{};
                    uavRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE);
                    fourierTargetUAV.ranges.emplace_back(uavRange);
                    uniforms.emplace_back(fourierTargetUAV);
                }

                auto& pipeline =
                    renderer.GetOrCreatePipeline("Inverse FFT ocean pass", PipelineStateType::Compute, settings, uniforms);

                // Horizontal FFT
                m_ifftRC.axisFlag = 0;
                // m_ifftRC.spectrumTextureView = spectrumData->spectrumTexture->GetSrv()->BindlessView();

                list.SetPipelineState(pipeline);
                list.BeginRender();

                list.SetRootConstant<IFFTRootConstants>(0, m_ifftRC);
                list.SetBindlessHeap(1);
                list.SetUnorderedAccessView(2, passData.fourierTarget);

                list.GetList()->Dispatch(1, OCEAN_SIZE, 1);

                list.EndRender();

                D3D12_RESOURCE_BARRIER uavBarrier = {};
                uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                uavBarrier.UAV.pResource = passData.fourierTarget->GetResource();

                list.GetList()->ResourceBarrier(1, &uavBarrier);

                // Vertical pass
                m_ifftRC.axisFlag = 1;

                list.SetPipelineState(pipeline);
                list.BeginRender();

                list.SetRootConstant<IFFTRootConstants>(0, m_ifftRC);
                list.SetBindlessHeap(1);
                list.SetUnorderedAccessView(2, passData.fourierTarget);

                list.GetList()->Dispatch(1, OCEAN_SIZE, 1);
                list.EndRender();

                passData.fourierTarget->Transition(list, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            });
    }

    void OceanPass::AssembleOceanPass(Renderer& renderer, RenderGraph& rg)
    {
        auto* passData = rg.AllocatePassData<AssembleOceanPassData>();
        auto* fourierData = rg.GetPassData<AssembleOceanPassData, IFFTPassData>();

        {
            TextureDesc desc;
            desc.width = OCEAN_SIZE;
            desc.height = OCEAN_SIZE;
            desc.depthOrArray = OCEAN_CASCADES;
            desc.format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            desc.type = TextureType::TEXTURE_3D;
            desc.name = "Displacement texture";
            desc.usage = TextureDesc::gpuOnly;
            desc.flag = static_cast<TextureDesc::ViewFlag>(TextureDesc::readWrite | TextureDesc::shaderResource);
            desc.shouldStayInCache = true;
            passData->displacementTexture = rg.CreateTransientTexture("Displacement texture", desc);
        }

        {
            TextureDesc desc;
            desc.width = OCEAN_SIZE;
            desc.height = OCEAN_SIZE;
            desc.depthOrArray = OCEAN_CASCADES;
            desc.format = DXGI_FORMAT_R16G16B16A16_FLOAT;
            desc.type = TextureType::TEXTURE_3D;
            desc.name = "Slope texture";
            desc.usage = TextureDesc::gpuOnly;
            desc.flag = static_cast<TextureDesc::ViewFlag>(TextureDesc::readWrite | TextureDesc::shaderResource);
            desc.shouldStayInCache = true;
            passData->slopeTexture = rg.CreateTransientTexture("Slope texture", desc);
        }

        rg.AddPass<AssembleOceanPassData>(
            "Assemble ocean pass",
            PassType::Compute,
            [&renderer, fourierData, this](AssembleOceanPassData& passData, CommandList& list) {
                PipelineStateSettings settings{};
                settings.shaderState.computeShader =
                    engine.GetShaderTracker()->GetOrCreateShader("Shaders/Ocean/AssembleOcean.slang");

                std::vector<Uniform> uniforms;

                Uniform rootConstant{0, 0, RootParams::RootResourceType::Constants, sizeof(AssembleOceanRootConstants)};
                uniforms.emplace_back(rootConstant);

                {
                    Uniform uni{0, 0, RootParams::RootResourceType::DescriptorTable};
                    CD3DX12_DESCRIPTOR_RANGE srvRange{};
                    srvRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_SRV,
                                  UINT_MAX,
                                  0,
                                  0,
                                  D3D12_DESCRIPTOR_RANGE_FLAG_DESCRIPTORS_VOLATILE); // Flag for bindles
                    uni.ranges.emplace_back(srvRange);
                    uniforms.emplace_back(uni);
                }

                {
                    Uniform displacementUAV{0, 0, RootParams::RootResourceType::DescriptorTable};
                    CD3DX12_DESCRIPTOR_RANGE uavRange{};
                    uavRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE);
                    displacementUAV.ranges.emplace_back(uavRange);
                    uniforms.emplace_back(displacementUAV);
                }

                {
                    Uniform slopeUAV{0, 0, RootParams::RootResourceType::DescriptorTable};
                    CD3DX12_DESCRIPTOR_RANGE uavRange{};
                    uavRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 1, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE);
                    slopeUAV.ranges.emplace_back(uavRange);
                    uniforms.emplace_back(slopeUAV);
                }

                auto& pipeline =
                    renderer.GetOrCreatePipeline("Assemble ocean pass", PipelineStateType::Compute, settings, uniforms);

                m_assembleRC.fourierTextureView = fourierData->fourierTarget->GetSrv()->BindlessView();

                list.SetPipelineState(pipeline);
                list.BeginRender();

                list.SetRootConstant<AssembleOceanRootConstants>(0, m_assembleRC);
                list.SetBindlessHeap(1);
                list.SetUnorderedAccessView(2, passData.displacementTexture);
                list.SetUnorderedAccessView(3, passData.slopeTexture);

                list.GetList()->Dispatch(OCEAN_SIZE / 8, OCEAN_SIZE / 8, 1);

                list.EndRender();

                D3D12_RESOURCE_BARRIER uavBarrier = {};
                uavBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
                uavBarrier.UAV.pResource = passData.displacementTexture->GetResource();
                // passData.displacementTexture->Transition(list, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
                passData.slopeTexture->Transition(list, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
            });
    }

    void OceanPass::FoamFilterPass(Renderer& renderer, RenderGraph& rg)
    {
        auto* passData = rg.AllocatePassData<FoamFilterPassData>();
        auto* assembledTextureData = rg.GetPassData<FoamFilterPassData, AssembleOceanPassData>();

        passData->displacementTexture = assembledTextureData->displacementTexture;
        passData->slopeTexture = assembledTextureData->slopeTexture;

        rg.AddPass<FoamFilterPassData>(
            "Foam filter ocean pass", PassType::Compute, [&renderer, this](FoamFilterPassData& passData, CommandList& list) {
                PipelineStateSettings settings{};
                settings.shaderState.computeShader =
                    engine.GetShaderTracker()->GetOrCreateShader("Shaders/Ocean/FoamFilter.slang");

                std::vector<Uniform> uniforms;

                {
                    Uniform displacementUAV{0, 0, RootParams::RootResourceType::DescriptorTable};
                    CD3DX12_DESCRIPTOR_RANGE uavRange{};
                    uavRange.Init(D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 0, 0, D3D12_DESCRIPTOR_RANGE_FLAG_NONE);
                    displacementUAV.ranges.emplace_back(uavRange);
                    uniforms.emplace_back(displacementUAV);
                }

                auto& pipeline =
                    renderer.GetOrCreatePipeline("Foam filter ocean pass", PipelineStateType::Compute, settings, uniforms);

                // m_assembleRC.fourierTextureView = fourierData->fourierTarget->GetSrv()->BindlessView();

                list.SetPipelineState(pipeline);
                list.BeginRender();

                list.SetUnorderedAccessView(0, passData.displacementTexture);

                // list.GetList()->Dispatch(OCEAN_SIZE / 8, OCEAN_SIZE / 8, 1);

                list.EndRender();

                passData.displacementTexture->Transition(list, D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE);
            });
    }

    void OceanPass::AddDrawOceanPass(Renderer& renderer, RenderGraph& rg)
    {
        auto* passData = rg.AllocatePassData<OceanPassData>();
        auto* pbrData = rg.GetPassData<OceanPassData, PbrPassData>();
        auto* fftOceanData = rg.GetPassData<OceanPassData, FoamFilterPassData>();

        passData->finalTexture = pbrData->finalTexture;
        passData->depthTexture = pbrData->depthTexture;

        rg.AddPass<OceanPassData>(
            "Ocean render pass",
            PassType::Graphics,
            [&renderer, fftOceanData, this](const OceanPassData& passData, CommandList& list) {
                PipelineStateSettings settings{};
                settings.shaderState.vertexShader = engine.GetShaderTracker()->GetOrCreateShader("Shaders/OceanRenderVert.slang");
                settings.shaderState.fragShader = engine.GetShaderTracker()->GetOrCreateShader("Shaders/OceanRenderFrag.slang");
                settings.depthStencilState.depthEnable = true;

                settings.renderTargetsFormat.push_back(passData.finalTexture->GetDesc().format);

                settings.shaderState.inputLayout.emplace_back(InputElement("POSITION", DXGI_FORMAT_R32G32B32_FLOAT, 0));
                settings.shaderState.inputLayout.emplace_back(
                    InputElement("COLOR", DXGI_FORMAT_R32G32B32_FLOAT, sizeof(glm::vec3)));
                settings.shaderState.inputLayout.emplace_back(
                    InputElement("NORMAL", DXGI_FORMAT_R32G32B32_FLOAT, sizeof(glm::vec3) * 2));
                settings.shaderState.inputLayout.emplace_back(
                    InputElement("TEXCOORD", DXGI_FORMAT_R32G32_FLOAT, sizeof(glm::vec3) * 3));

                std::vector<Uniform> uniforms;

                Uniform rootConstant{0, 0, RootParams::RootResourceType::Constants, sizeof(OceanRenderRootConstants)};
                uniforms.emplace_back(rootConstant);

                Uniform sceneCameraUni{1, 0, RootParams::RootResourceType::ConstantBufferView};
                uniforms.emplace_back(sceneCameraUni);

                Uniform oceanDataUni{2, 0, RootParams::RootResourceType::ConstantBufferView};
                uniforms.emplace_back(oceanDataUni);

                // Bindless resources
                {
                    Uniform uni{0, 0, RootParams::RootResourceType::DescriptorTable};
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
                    uni.ranges.emplace_back(srvRange);
                    uni.ranges.emplace_back(srvRange1);

                    uniforms.emplace_back(uni);
                }

                {
                    Uniform uni{0, 0, RootParams::RootResourceType::StaticSampler};
                    uni.samplerState.filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
                    uni.samplerState.addressMode = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
                    uni.samplerState.addressModeW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
                    uniforms.emplace_back(uni);
                }

                auto& pipeline =
                    renderer.GetOrCreatePipeline("Ocean render pass", PipelineStateType::Graphics, settings, uniforms);

                // Rendering
                auto ecs = engine.GetECS();

                const SceneCameraData& sceneData = GetSceneData();
                m_oceanChunkSystem->Update(glm::vec3(sceneData.position), sceneData.frustum, m_frustumCullingEnabled);

                list.SetPipelineState(pipeline);
                list.BeginRender(
                    {passData.finalTexture}, {ClearOperation::Store}, passData.depthTexture, DSClearOperation::Store);

                m_oceanRC.displacementMapView = fftOceanData->displacementTexture->GetSrv()->BindlessView();
                m_oceanRC.slopeMapView = fftOceanData->slopeTexture->GetSrv()->BindlessView();
                if (renderer.irradianceMap) { m_oceanRC.irradianceView = renderer.irradianceMap->GetSrv()->BindlessView(); }
                if (renderer.specularMap) { m_oceanRC.specularView = renderer.specularMap->GetSrv()->BindlessView(); }

                for (const auto& chunk : m_oceanChunkSystem->GetOceanChunks())
                {
                    if (!chunk.isVisible) continue;

                    m_oceanRC.modelMatrix = ecs->GetComponent<Transform>(chunk.entity).GetWorldMatrix();

                    list.SetRootConstant<OceanRenderRootConstants>(0, m_oceanRC);
                    list.SetConstantBufferView(1, GetSceneDataAddress());
                    list.SetConstantBufferView(2, m_oceanRenderDataBuffer.Get().get());
                    list.SetBindlessHeap(3);

                    list.GetList()->IASetVertexBuffers(0, 1, &m_oceanVertices[chunk.lod]->GetVBView()->View());
                    list.GetList()->IASetIndexBuffer(&m_oceanIndices[chunk.lod]->GetIBView()->View());
                    list.GetList()->DrawIndexedInstanced(m_drawCount[chunk.lod], 1, 0, 0, 0);
                }

                list.EndRender();
            });
    }

    void OceanPass::GenerateOceanPlane(uint32_t resolution)
    {
        float size = 64.0f;
        float halfSize = size / 2.0f;

        for (uint32_t i = 0; i < MAX_OCEAN_LOD; i++)
        {
            float step = size / (resolution / static_cast<float>(1 << i));

            std::vector<Vertex> vertices;
            vertices.reserve(static_cast<size_t>(resolution) * static_cast<size_t>(resolution));

            // Generate vertices
            for (uint32_t z = 0; z <= resolution; z++)
            {
                for (uint32_t x = 0; x <= resolution; x++)
                {
                    Vertex vertex;
                    vertex.position = {-halfSize + x * step, 0.0f, -halfSize + z * step};
                    vertex.color = {1.0f, 1.0f, 1.0f};
                    vertex.normal = {0.0f, 1.0f, 0.0f};
                    vertex.uv = {(float)x / resolution, (float)z / resolution};
                    vertices.push_back(vertex);
                }
            }

            BufferDesc vDesc{};
            vDesc.usage = BufferUsage::Vertex;
            vDesc.access = MemoryAccess::GpuOnly;
            m_oceanVertices[i] = std::make_unique<GPUBuffer>(vDesc);
            m_oceanVertices[i]->CreateVertexBuffer(vertices);

            std::vector<uint32_t> indices;
            indices.reserve(static_cast<size_t>(resolution) * static_cast<size_t>(resolution) * 6);

            // Generate indices
            for (uint32_t z = 0; z < resolution; z++)
            {
                for (uint32_t x = 0; x < resolution; x++)
                {
                    uint32_t topLeft = z * (resolution + 1) + x;
                    uint32_t topRight = topLeft + 1;
                    uint32_t bottomLeft = (z + 1) * (resolution + 1) + x;
                    uint32_t bottomRight = bottomLeft + 1;

                    indices.push_back(topLeft);
                    indices.push_back(bottomLeft);
                    indices.push_back(topRight);

                    indices.push_back(topRight);
                    indices.push_back(bottomLeft);
                    indices.push_back(bottomRight);
                }
            }

            BufferDesc iDesc{};
            m_oceanIndices[i] = std::make_unique<GPUBuffer>(vDesc);
            m_oceanIndices[i]->CreateIndexBuffer(indices);

            m_drawCount[i] = indices.size();
        }
    }

    std::pair<float, float> OceanPass::BoxMuller(float u1, float u2)
    {
        float mag = sqrtf(-2.0f * logf(u1 + 1e-6f)); // safe gaurd againts log(0)
        float z0 = mag * cosf(2.0f * 3.14159265f * u2);
        float z1 = mag * sinf(2.0f * 3.14159265f * u2);
        return {z0, z1};
    }
} // namespace Wild

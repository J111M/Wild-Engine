#include "Renderer/Passes/GBufferPass.hpp"

namespace Wild
{
    void GBufferPass::Add(Renderer& renderer, RenderGraph& rg)
    {
        auto* passData = rg.AllocatePassData<GBufferPassData>();

        // Albedo
        {
            TextureDesc desc;
            desc.width = engine.GetGfxContext()->GetWidth();
            desc.height = engine.GetGfxContext()->GetHeight();
            desc.format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.name = "Albedo render target";
            desc.usage = TextureDesc::gpuOnly;
            desc.flag = static_cast<TextureDesc::ViewFlag>(TextureDesc::renderTarget | TextureDesc::shaderResource);
            passData->albedoRoughnessTexture = rg.CreateTransientTexture("AlbedoRoughnessTexture", desc);
        }

        // Normals
        {
            TextureDesc desc;
            desc.width = engine.GetGfxContext()->GetWidth();
            desc.height = engine.GetGfxContext()->GetHeight();
            desc.format = DXGI_FORMAT_R16G16B16A16_UNORM;
            desc.name = "Normal render target";
            desc.usage = TextureDesc::gpuOnly;
            desc.flag = static_cast<TextureDesc::ViewFlag>(TextureDesc::renderTarget | TextureDesc::shaderResource);
            passData->normalMetallicTexture = rg.CreateTransientTexture("NormalMetallicTexture", desc);
        }

        // emissive
        {
            TextureDesc desc;
            desc.width = engine.GetGfxContext()->GetWidth();
            desc.height = engine.GetGfxContext()->GetHeight();
            desc.format = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.name = "Emissive render target";
            desc.usage = TextureDesc::gpuOnly;
            desc.flag = static_cast<TextureDesc::ViewFlag>(TextureDesc::renderTarget | TextureDesc::shaderResource);
            passData->emissiveTexture = rg.CreateTransientTexture("EmissiveTexture", desc);
        }

        // DepthStencil
        {
            TextureDesc desc;
            desc.width = engine.GetGfxContext()->GetWidth();
            desc.height = engine.GetGfxContext()->GetHeight();
            desc.name = "DepthStencil Texture";
            desc.usage = TextureDesc::gpuOnly;
            desc.flag = static_cast<TextureDesc::ViewFlag>(
                TextureDesc::depthStencil | TextureDesc::shaderResource); // Automatically uses depth stencil format
            passData->depthTexture = rg.CreateTransientTexture("DepthStencil", desc);
        }

        rg.AddPass<GBufferPassData>(
            "Clear G-buffer pass", PassType::Graphics, [](const GBufferPassData& passData, CommandList& list) {
                list.ClearRenderTarget(*passData.albedoRoughnessTexture);
                list.ClearRenderTarget(*passData.normalMetallicTexture);
                list.ClearRenderTarget(*passData.emissiveTexture);

                passData.depthTexture->Transition(list, D3D12_RESOURCE_STATE_DEPTH_WRITE);
                list.ClearDepthStencil(*passData.depthTexture, DSClearOperation::DepthClear);
            });
    }
} // namespace Wild

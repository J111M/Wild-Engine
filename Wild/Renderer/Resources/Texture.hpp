#pragma once

#include "Renderer/Resources/D3D12Resource.hpp"

#include "Tools/D3D12Common.hpp"
#include "Tools/States.hpp"
#include "Tools/D3D12Views.hpp"

#include <filesystem>
#include <string>

namespace Wild
{
    struct TextureDesc
    {
        enum UsageFlag : uint32_t
        {
            cpuWrite = 1 << 1,
            gpuOnly = 1 << 2,
        };

        enum ViewFlag : uint32_t
        {
            none = 0,
            shaderResource = 1 << 1,
            renderTarget = 1 << 2,
            depthStencil = 1 << 3,
            readWrite = 1 << 4,
        };

        TextureType type = TextureType::TEXTURE_2D;
        UsageFlag usage = cpuWrite;
        uint32_t width{0};
        uint32_t height{0};
        uint32_t depthOrArray{1};
        uint32_t mips{1};

        // TODO make abstracted format type
        DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM;

        ViewFlag flag = none;

        // Bool to make sure texture is not deleted when the cache is flushed this is a temporary feature
        bool shouldStayInCache = false;

        std::string name = "default";
    };

    class Texture
    {
      public:
        // For loading texture from disk
        Texture(const std::string& filePath, TextureType type = TextureType::TEXTURE_2D, uint32_t mips = 0,
                DXGI_FORMAT format = DXGI_FORMAT_R8G8B8A8_UNORM);
        Texture(const TextureDesc& desc);
        // For swapchain rendertargets
        Texture(const TextureDesc& desc, ComPtr<ID3D12Resource> resource, D3D12_RESOURCE_STATES initialState);
        ~Texture() {};

        void Transition(CommandList& list, D3D12_RESOURCE_STATES newState);
        // void Barrier(CommandList& list, BarrierType type);

        // TODO move to HDRI class
        void CopyToDisk(const std::string& filePath);
        bool LoadFromDisk(const std::string& loadPath);

        ID3D12Resource* GetResource() { return m_resource->Handle().Get(); }
        TextureDesc GetDesc() { return m_desc; }
        D3D12_RESOURCE_STATES GetState() const { return m_resource->GetCurrentState(); }

        uint32_t Width() const { return m_desc.width; }
        uint32_t Height() const { return m_desc.height; }

        std::shared_ptr<RenderTargetView> GetRtv() const;
        std::shared_ptr<RenderTargetView> GetRtv(uint32_t index) const;
        bool UsesRtvArray() const { return m_rtvArrayAvailiable; };

        std::shared_ptr<UnorderedAccessView> GetUav() const;
        std::shared_ptr<UnorderedAccessView> GetUav(uint32_t index) const;
        bool UsesUavArray() const { return m_uavArrayAvailiable; };

        std::shared_ptr<DepthStencilView> GetDsv() const;
        std::shared_ptr<ShaderResourceView> GetSrv() const;

        bool IsLoaded() const { return m_loadedFromDisk; }

      private:
        void CreateTexture(const std::string& filePath);
        void CreateCubeMapTexture(const std::string& filePath);
        void CreateSkyboxTexture(const std::string& filePath);

        // TODO move to hdri class
        float f16Tof32(uint16_t h);
        uint16_t f32Tof16(float f);

        std::unique_ptr<D3D12Resource> m_resource;

        std::shared_ptr<RenderTargetView> m_rtv;

        // Rtv support for rendering to a cubemap texture
        std::vector<std::shared_ptr<RenderTargetView>> m_rtvArray;
        bool m_rtvArrayAvailiable = false;

        std::shared_ptr<UnorderedAccessView> m_uav;

        // Uav support for cubemap textures
        std::vector<std::shared_ptr<UnorderedAccessView>> m_uavArray;
        bool m_uavArrayAvailiable = false;

        std::shared_ptr<DepthStencilView> m_dsv;
        std::shared_ptr<ShaderResourceView> m_srv;

        TextureDesc m_desc;

        // TODO move to hdri class
        bool m_loadedFromDisk = false;

        // Name for all cube faces
        std::string arr[6] = {"px.hdr", "nx.hdr", "py.hdr", "ny.hdr", "pz.hdr", "nz.hdr"};
    };
} // namespace Wild

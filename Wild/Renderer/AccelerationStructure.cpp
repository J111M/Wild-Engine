#include "Renderer/AccelerationStructure.hpp"

namespace Wild
{
    AccelerationStructureManager::AccelerationStructureManager()
    {
        if (engine.GetGfxContext()->GetCapabilities().SupportsRayTracing()) { m_raytracingSupported = true; }
    }

    uint32_t AccelerationStructureManager::AddMeshInfo(const MeshInstanceInfo& infoDesc)
    {
        if (m_raytracingSupported)
        {
            m_tlasMeshData.emplace_back(infoDesc);

            return static_cast<uint32_t>(m_tlasMeshData.size() - 1);
        }

        return InvalidIndex;
    }

    uint32_t AccelerationStructureManager::AddTopLevelAS(uint32_t blasIndex, const glm::mat4& transform, uint32_t instanceID,
                                                         uint32_t hitGroupIndex, uint8_t mask)
    {
        if (m_raytracingSupported)
        {
            m_markDirty = true;
            m_instancesChanged = true;

            const TLASInstance instance{blasIndex, transform, instanceID, hitGroupIndex, mask};
            if (!m_freeInstances.empty())
            {
                const uint32_t index = m_freeInstances.back();
                m_freeInstances.pop_back();
                m_dynamicTlasInstances[index] = instance;
                return index;
            }

            m_dynamicTlasInstances.push_back(instance);
            return static_cast<uint32_t>(m_dynamicTlasInstances.size() - 1);
        }

        return InvalidIndex;
    }

    // TODO add support for different geometry types than opaque
    uint32_t AccelerationStructureManager::AddBottomLevelAS(D3D12_RAYTRACING_GEOMETRY_DESC* geomDescs, uint32_t geomCount,
                                                            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAGS flags)
    {
        if (m_raytracingSupported)
        {
            BLASEntry entry{};

            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
            inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL;
            inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
            inputs.NumDescs = geomCount;
            inputs.pGeometryDescs = geomDescs;
            inputs.Flags = flags;

            auto gfxContext = engine.GetGfxContext();

            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO prebuild = {};
            gfxContext->GetDevice7()->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &prebuild);

            BufferDesc scratchDesc{};
            scratchDesc.size = prebuild.ScratchDataSizeInBytes;
            scratchDesc.usage = BufferUsage::ShaderWrite;
            scratchDesc.access = MemoryAccess::GpuOnly;
            entry.scratch = std::make_unique<GPUBuffer>(scratchDesc);

            BufferDesc resultDesc{};
            resultDesc.size = prebuild.ResultDataMaxSizeInBytes;
            resultDesc.usage = BufferUsage::AccelerationStruct;
            resultDesc.access = MemoryAccess::GpuOnly;
            entry.result = std::make_unique<GPUBuffer>(resultDesc);

            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC buildDesc = {};
            buildDesc.Inputs = inputs;
            buildDesc.ScratchAccelerationStructureData = entry.scratch->GetBuffer()->GetGPUVirtualAddress();
            buildDesc.DestAccelerationStructureData = entry.result->GetBuffer()->GetGPUVirtualAddress();

            auto list = CommandList(D3D12_COMMAND_LIST_TYPE_DIRECT);

            list.GetList4()->BuildRaytracingAccelerationStructure(&buildDesc, 0, nullptr);

            D3D12_RESOURCE_BARRIER barrier = {};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            barrier.UAV.pResource = entry.result->GetBuffer();
            list.GetList()->ResourceBarrier(1, &barrier);

            // Execute the command list
            list.Close();
            gfxContext->GetCommandQueue(QueueType::Direct)->ExecuteList(list);
            gfxContext->GetCommandQueue(QueueType::Direct)->WaitForFence();

            uint32_t index = static_cast<uint32_t>(m_blasEntries.size());
            m_blasEntries.push_back(std::move(entry));

            // Return index for tlas instance
            return index;
        }

        return InvalidIndex;
    }

    void AccelerationStructureManager::UpdateTransform(uint32_t instanceIndex, const glm::mat4& transform)
    {
        if (m_raytracingSupported)
        {
            m_dynamicTlasInstances[instanceIndex].transform = transform;
            m_markDirty = true;
        }
    }

    void AccelerationStructureManager::RemoveInstance(uint32_t instanceIndex)
    {
        if (m_raytracingSupported)
        {
            // Transforms keep their index, so the other instances can't move
            m_dynamicTlasInstances[instanceIndex].active = false;
            m_freeInstances.push_back(instanceIndex);
            m_markDirty = true;
            m_instancesChanged = true;
        }
    }

    void AccelerationStructureManager::UploadMeshInfo()
    {
        if (m_meshIdBuffer && m_uploadedMeshInfos == m_tlasMeshData.size()) return;

        const uint64_t size = static_cast<uint64_t>(sizeof(MeshInstanceInfo)) * m_tlasMeshData.size();

        if (!m_meshIdBuffer || m_meshIdBuffer->GetSize() < size)
        {
            BufferDesc desc{};
            desc.size = std::max(static_cast<uint64_t>(sizeof(MeshInstanceInfo)) * m_initialCapacity, size + size / 2);
            desc.stride = sizeof(MeshInstanceInfo);
            desc.usage = BufferUsage::ShaderWrite;
            desc.access = MemoryAccess::GpuOnly;
            desc.name = "Mesh instance info";
            m_meshIdBuffer = std::make_shared<GPUBuffer>(desc);
        }

        if (size > 0) m_meshIdBuffer->UploadToGPU(m_tlasMeshData.data(), size);
        m_uploadedMeshInfos = m_tlasMeshData.size();
    }

    void AccelerationStructureManager::UpdateTLAS()
    {
        if (m_raytracingSupported)
        {
            if (!m_markDirty && m_tlasResult) { return; }
            UploadMeshInfo();

            // Instance description
            std::vector<D3D12_RAYTRACING_INSTANCE_DESC> instanceDescs;
            instanceDescs.reserve(m_dynamicTlasInstances.size());

            for (const auto& inst : m_dynamicTlasInstances)
            {
                if (!inst.active) continue;

                D3D12_RAYTRACING_INSTANCE_DESC& desc = instanceDescs.emplace_back();

                // Dx12 expects 3x4 row major so convert it over
                glm::mat4 t = glm::transpose(inst.transform);
                memcpy(desc.Transform, &t, sizeof(desc.Transform));

                desc.InstanceID = inst.instanceID;
                desc.InstanceMask = inst.mask;
                desc.InstanceContributionToHitGroupIndex = inst.hitGroupIndex;
                desc.Flags = D3D12_RAYTRACING_INSTANCE_FLAG_NONE;
                desc.AccelerationStructure = m_blasEntries[inst.blasIndex].result->GetBuffer()->GetGPUVirtualAddress();
            }

            // Write the instance descs into this frame's upload buffer, growing it when the instance count outgrows it
            const uint64_t instanceDataSize =
                static_cast<uint64_t>(sizeof(D3D12_RAYTRACING_INSTANCE_DESC)) * instanceDescs.size();

            // An empty scene still gets a TLAS, otherwise rays keep hitting the meshes that were just deleted
            D3D12_GPU_VIRTUAL_ADDRESS instanceDescsAddress = 0;
            if (!instanceDescs.empty())
            {
                auto& instanceDescsBuffer = m_instanceDescsBuffers.Get();
                EnsureUploadBuffer(instanceDescsBuffer, instanceDataSize, "TLAS instance descs");
                instanceDescsBuffer->Allocate(instanceDescs.data(), instanceDataSize);
                instanceDescsAddress = instanceDescsBuffer->GetBuffer()->GetGPUVirtualAddress();
            }

            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs = {};
            inputs.Type = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
            inputs.DescsLayout = D3D12_ELEMENTS_LAYOUT_ARRAY;
            inputs.NumDescs = static_cast<uint32_t>(instanceDescs.size());
            inputs.InstanceDescs = instanceDescsAddress;
            inputs.Flags = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PREFER_FAST_TRACE |
                D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;

            D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO prebuild = {};
            engine.GetGfxContext()->GetDevice7()->GetRaytracingAccelerationStructurePrebuildInfo(&inputs, &prebuild);

            if (!m_tlasResult || m_tlasResultSize < prebuild.ResultDataMaxSizeInBytes)
            {
                m_tlasScratch.reset();
                m_tlasResult.reset();
                m_tlasUpdateScratch.reset();

                BufferDesc scratchDesc{};
                scratchDesc.size = prebuild.ScratchDataSizeInBytes;
                scratchDesc.usage = BufferUsage::ShaderWrite;
                scratchDesc.access = MemoryAccess::GpuOnly;
                m_tlasScratch = std::make_unique<GPUBuffer>(scratchDesc);

                BufferDesc resultDesc{};
                resultDesc.size = prebuild.ResultDataMaxSizeInBytes;
                resultDesc.usage = BufferUsage::AccelerationStruct;
                resultDesc.access = MemoryAccess::GpuOnly;
                m_tlasResult = std::make_unique<GPUBuffer>(resultDesc);
                m_tlasResultSize = prebuild.ResultDataMaxSizeInBytes;

                // Update scratch
                BufferDesc updateScratchDesc{};
                updateScratchDesc.size = prebuild.UpdateScratchDataSizeInBytes;
                updateScratchDesc.usage = BufferUsage::ShaderWrite;
                updateScratchDesc.access = MemoryAccess::GpuOnly;
                m_tlasUpdateScratch = std::make_unique<GPUBuffer>(updateScratchDesc);
            }

            D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC buildDesc = {};
            buildDesc.Inputs = inputs;
            buildDesc.DestAccelerationStructureData = m_tlasResult->GetBuffer()->GetGPUVirtualAddress();

            if (!m_instancesChanged)
            {
                buildDesc.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
                buildDesc.SourceAccelerationStructureData = m_tlasResult->GetBuffer()->GetGPUVirtualAddress();
                buildDesc.ScratchAccelerationStructureData = m_tlasUpdateScratch->GetBuffer()->GetGPUVirtualAddress();
            }
            else
            {
                buildDesc.ScratchAccelerationStructureData = m_tlasScratch->GetBuffer()->GetGPUVirtualAddress();
            }

            auto cmd = engine.GetGfxContext()->GetCommandList();

            cmd->GetList4()->BuildRaytracingAccelerationStructure(&buildDesc, 0, nullptr);

            D3D12_RESOURCE_BARRIER barrier{};
            barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
            barrier.UAV.pResource = m_tlasResult->GetBuffer();
            cmd->GetList()->ResourceBarrier(1, &barrier);

            m_markDirty = false;
            m_instancesChanged = false;
        }
    }
} // namespace Wild

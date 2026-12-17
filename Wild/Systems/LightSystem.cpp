#include "Systems/LightSystem.hpp"

#include "Renderer/Resources/LightTypes.hpp"

#include <vector>

namespace Wild
{
    LightSystem::LightSystem()
    {
        BufferDesc desc{};
        desc.size = sizeof(PointLight) * MAX_POINT_LIGHTS;
        desc.usage = BufferUsage::Constant;
        desc.access = MemoryAccess::CpuToGpu;
        for (auto& buffer : m_pointLightBuffers)
            buffer = std::make_shared<GPUBuffer>(desc);
    }

    void LightSystem::MoveLights(const float dt)
    {
        auto movingLights = engine.GetECS()->GetRegistry().view<LightMovement, Transform>();

        for (auto [entity, movement, transform] : movingLights.each())
        {
            movement.time += dt;
            transform.SetPosition(movement.center + movement.range * glm::sin(movement.speed * movement.time + movement.phase));
        }
    }

    void LightSystem::Update(const float dt)
    {
        MoveLights(dt);

        auto ecs = engine.GetECS();

        std::vector<PointLight> lightData;
        auto lightsView = ecs->GetRegistry().view<PointLight, Transform>();

        for (auto [entity, pointLight, transform] : lightsView.each())
        {
            PointLight gpuLight{};
            gpuLight.position = transform.GetPosition();
            gpuLight.colorIntensity = pointLight.colorIntensity;
            lightData.emplace_back(gpuLight);
        }

        // The GPU buffer holds MAX_POINT_LIGHTS lights, extra lights are dropped so the shader never reads past the end
        const size_t lightCount = std::min(lightData.size(), static_cast<size_t>(MAX_POINT_LIGHTS));
        m_pointLightCount = static_cast<uint32_t>(lightCount);
        if (lightCount > 0) { GetPointLightBuffer()->Allocate(lightData.data(), lightCount * sizeof(PointLight)); }
    }
} // namespace Wild

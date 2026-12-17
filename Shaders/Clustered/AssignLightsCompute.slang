#include "../Helper/SceneData.slang"
#include "ClusterData.slang"
#include "PointLightData.slang"

// Based on https://github.com/DaveH355/clustered-shading

cbuffer RootConstants : register(b0)
{
    uint numPointLights;
    float lightCutoff; // Radiance below which a light no longer contributes
}

ConstantBuffer<SceneCameraData> sceneCamera : register(b1);

StructuredBuffer<PointLight> pointLights : register(t0);

RWStructuredBuffer<Cluster> clusters : register(u0);

bool SphereIntersectsAABB(float3 center, float radius, float3 aabbMin, float3 aabbMax)
{
    float3 toClosestPoint = clamp(center, aabbMin, aabbMax) - center;
    return dot(toClosestPoint, toClosestPoint) <= radius * radius;
}

// Every thread tests all lights against a single cluster and only writes to that cluster, this means we don't need atomics
[shader("compute")]
[numthreads(128, 1, 1)]
void main(uint3 id: SV_DispatchThreadID)
{
    uint clusterIndex = id.x;
    if (clusterIndex >= CLUSTER_COUNT) return;

    float3 aabbMin = clusters[clusterIndex].minPoint.xyz;
    float3 aabbMax = clusters[clusterIndex].maxPoint.xyz;

    uint count = 0;
    for (uint i = 0; i < numPointLights && count < MAX_LIGHTS_PER_CLUSTER; i++)
    {
        PointLight light = pointLights[i];

        float radius = GetLightRadius(light, lightCutoff);
        if (radius <= 0.0) continue;

        // The cluster bounds are in view space
        float3 center = mul(sceneCamera.view, float4(light.lightPosition.xyz, 1.0)).xyz;

        if (SphereIntersectsAABB(center, radius, aabbMin, aabbMax))
        {
            clusters[clusterIndex].lightIndices[count] = i;
            count++;
        }
    }

    // Overwrites the count of the previous frame, the bounds are kept because they are not rebuilt every frame
    clusters[clusterIndex].count = count;
}

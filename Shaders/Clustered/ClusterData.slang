#pragma once

// Mirrors the cluster constants and Cluster struct in Wild/Renderer/Passes/ClusteredLightPass.hpp, keep both in sync.
#define CLUSTER_GRID_X 12
#define CLUSTER_GRID_Y 12
#define CLUSTER_GRID_Z 24
#define CLUSTER_COUNT (CLUSTER_GRID_X * CLUSTER_GRID_Y * CLUSTER_GRID_Z)
#define MAX_LIGHTS_PER_CLUSTER 100

struct Cluster
{
    float4 minPoint; // View space AABB
    float4 maxPoint;
    uint count;
    uint lightIndices[MAX_LIGHTS_PER_CLUSTER]; // Indices into the point light buffer
    uint padding[3];                           // The C++ struct is aligned to 16 bytes
};

uint GetClusterIndex(uint3 tile) { return tile.x + tile.y * CLUSTER_GRID_X + tile.z * CLUSTER_GRID_X * CLUSTER_GRID_Y; }

// The cluster a pixel is in, the reverse of how ClusteredCompute divides the view frustum
uint GetClusterIndex(float2 pixelPosition, float viewDepth, float2 screenDimensions, float zNear, float zFar)
{
    float slice = log(abs(viewDepth) / zNear) * CLUSTER_GRID_Z / log(zFar / zNear);
    float2 tileSize = screenDimensions / float2(CLUSTER_GRID_X, CLUSTER_GRID_Y);

    // There is no far plane, everything past zFar is in the last slice
    float3 tile = clamp(float3(pixelPosition / tileSize, slice), 0.0,
                        float3(CLUSTER_GRID_X - 1, CLUSTER_GRID_Y - 1, CLUSTER_GRID_Z - 1));
    return GetClusterIndex(uint3(tile));
}

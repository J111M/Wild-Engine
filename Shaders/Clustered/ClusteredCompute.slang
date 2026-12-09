#include "../Helper/SceneData.slang"

// Mirrors the cluster constants and Cluster struct in Wild/Renderer/Passes/ClusteredLightPass.hpp, keep both in sync.
#define CLUSTER_GRID_X 12
#define CLUSTER_GRID_Y 12
#define CLUSTER_GRID_Z 24
#define MAX_LIGHTS_PER_CLUSTER 100

struct Cluster
{
    float4 minPoint; // View space AABB
    float4 maxPoint;
    uint count;
    uint lightIndices[MAX_LIGHTS_PER_CLUSTER];
};

cbuffer RootConstants : register(b0)
{
    float2 screenDimensions;
}

ConstantBuffer<SceneCameraData> sceneCamera : register(b1);

RWStructuredBuffer<Cluster> clusters : register(u0);

// Screen pixel to a view space point on the near plane
float3 ScreenToView(float2 screenCoord)
{
    float2 uv = screenCoord / screenDimensions;

    // D3D screen space has y pointing down and the near plane at depth 0
    float4 ndc = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.0, 1.0);

    float4 viewCoord = mul(sceneCamera.inverseProjection, ndc);
    return viewCoord.xyz / viewCoord.w;
}

// Intersection of the line through two points with a plane perpendicular to the view z axis
float3 LineIntersectionWithZPlane(float3 startPoint, float3 endPoint, float zDistance)
{
    float3 direction = endPoint - startPoint;
    float3 normal = float3(0.0, 0.0, -1.0); // The camera looks down -z

    float t = (zDistance - dot(normal, startPoint)) / dot(normal, direction);
    return startPoint + t * direction;
}

[shader("compute")]
[numthreads(4, 4, 4)]
void main(uint3 id: SV_DispatchThreadID)
{
    if (any(id >= uint3(CLUSTER_GRID_X, CLUSTER_GRID_Y, CLUSTER_GRID_Z))) return;

    uint clusterIndex = id.x + id.y * CLUSTER_GRID_X + id.z * CLUSTER_GRID_X * CLUSTER_GRID_Y;
    float2 tileSize = screenDimensions / float2(CLUSTER_GRID_X, CLUSTER_GRID_Y);

    // Tile corners on the near plane in view space
    float3 minTile = ScreenToView(id.xy * tileSize);
    float3 maxTile = ScreenToView((id.xy + 1) * tileSize);

    // Exponential depth slices, the projection is infinite so the far distance comes from the camera's shadow distance
    float zNear = sceneCamera.nearFarFovAspect.x;
    float zFar = sceneCamera.nearFarFovAspect.y;
    float planeNear = zNear * pow(zFar / zNear, id.z / float(CLUSTER_GRID_Z));
    float planeFar = zNear * pow(zFar / zNear, (id.z + 1) / float(CLUSTER_GRID_Z));

    // Rays from the eye through the tile corners, cut at the slice's near and far planes
    float3 eye = float3(0.0, 0.0, 0.0);
    float3 minPointNear = LineIntersectionWithZPlane(eye, minTile, planeNear);
    float3 minPointFar = LineIntersectionWithZPlane(eye, minTile, planeFar);
    float3 maxPointNear = LineIntersectionWithZPlane(eye, maxTile, planeNear);
    float3 maxPointFar = LineIntersectionWithZPlane(eye, maxTile, planeFar);

    // Screen y is flipped compared to view y, so take the bounds over all four points
    float3 minPoint = min(min(minPointNear, minPointFar), min(maxPointNear, maxPointFar));
    float3 maxPoint = max(max(minPointNear, minPointFar), max(maxPointNear, maxPointFar));

    clusters[clusterIndex].minPoint = float4(minPoint, 0.0);
    clusters[clusterIndex].maxPoint = float4(maxPoint, 0.0);
    clusters[clusterIndex].count = 0;
}

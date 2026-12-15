#include "TexturePreviewCommon.slang"

// x = min, y = max of the finite shown values, x > y when there were none
RWStructuredBuffer<float4> Result : register(u0);

#define GROUP_SIZE 16
#define GROUP_THREADS (GROUP_SIZE * GROUP_SIZE)

groupshared float g_min[GROUP_THREADS];
groupshared float g_max[GROUP_THREADS];

// One group walks the whole mip, it only runs when the auto range button is pressed
[shader("compute")]
[numthreads(GROUP_SIZE, GROUP_SIZE, 1)]
void main(uint3 groupThreadID: SV_GroupThreadID, uint groupIndex: SV_GroupIndex)
{
    float lowest = 3.4e38f;
    float highest = -3.4e38f;
    const uint components = ShownComponents();

#if SOURCE_DIM == DIM_CUBE
    const uint firstFace = cubeLayout == LAYOUT_FACE ? slice : 0;
    const uint lastFace = cubeLayout == LAYOUT_FACE ? slice : 5;
    for (uint face = firstFace; face <= lastFace; face++)
#endif
    {
        for (uint y = groupThreadID.y; y < srcSize.y; y += GROUP_SIZE)
        {
            for (uint x = groupThreadID.x; x < srcSize.x; x += GROUP_SIZE)
            {
#if SOURCE_DIM == DIM_CUBE
                const float4 texel = SampleDirection(FaceDirection(face, (float2(x, y) + 0.5f) / float2(srcSize)));
#else
                const float4 texel = LoadTexel(uint2(x, y));
#endif
                // Background depth would always win the max
                if ((flags & FLAG_DEPTH) != 0 && depthMode != 0 && texel.r >= 1.0f) continue;

                const float3 value = SelectChannels(texel);
                for (uint i = 0; i < components; i++)
                {
                    if (!isfinite(value[i])) continue;
                    lowest = min(lowest, value[i]);
                    highest = max(highest, value[i]);
                }
            }
        }
    }

    g_min[groupIndex] = lowest;
    g_max[groupIndex] = highest;
    GroupMemoryBarrierWithGroupSync();

    for (uint stride = GROUP_THREADS / 2; stride > 0; stride >>= 1)
    {
        if (groupIndex < stride)
        {
            g_min[groupIndex] = min(g_min[groupIndex], g_min[groupIndex + stride]);
            g_max[groupIndex] = max(g_max[groupIndex], g_max[groupIndex + stride]);
        }
        GroupMemoryBarrierWithGroupSync();
    }

    if (groupIndex == 0) Result[0] = float4(g_min[0], g_max[0], 0.0f, 0.0f);
}

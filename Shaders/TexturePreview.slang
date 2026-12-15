#include "TexturePreviewCommon.slang"

RWTexture2D<float4> Output : register(u0);

float3 LinearToSrgb(float3 c)
{
    return select(c <= 0.0031308f, c * 12.92f, 1.055f * pow(c, 1.0f / 2.4f) - 0.055f);
}

// NaN shows as magenta, infinities saturate like any other out of range value
float3 MapToDisplay(float3 value)
{
    if (any(isnan(value))) return float3(1.0f, 0.0f, 1.0f);

    value = clamp(value, -1e30f, 1e30f);
    float3 color = saturate((value - rangeMin) * rangeScale);
    if ((flags & FLAG_GAMMA) != 0) color = LinearToSrgb(color);
    return color;
}

#if SOURCE_DIM == DIM_CUBE
bool CubeDirection(float2 uv, out float3 direction)
{
    direction = float3(0.0f, 0.0f, 1.0f);

    if (cubeLayout == LAYOUT_FACE)
    {
        direction = FaceDirection(slice, uv);
        return true;
    }

    if (cubeLayout == LAYOUT_LATLONG)
    {
        const float phi = (uv.x * 2.0f - 1.0f) * PI;
        const float theta = uv.y * PI;
        direction = float3(sin(theta) * sin(phi), cos(theta), sin(theta) * cos(phi));
        return true;
    }

    // Horizontal cross: +Y on top, -X +Z +X -Z in the middle, -Y below
    const float2 cell = uv * float2(4.0f, 3.0f);
    const uint2 index = min(uint2(cell), uint2(3, 2));
    const float2 local = cell - float2(index);

    int face = -1;
    if (index.y == 1)
    {
        const int middle[4] = {1, 4, 0, 5};
        face = middle[index.x];
    }
    else if (index.x == 1)
    {
        face = index.y == 0 ? 2 : 3;
    }

    if (face < 0) return false;

    direction = FaceDirection(uint(face), local);
    return true;
}
#endif

[shader("compute")]
[numthreads(8, 8, 1)]
void main(uint3 threadID: SV_DispatchThreadID)
{
    if (threadID.x >= dstSize.x || threadID.y >= dstSize.y) return;

    // Up to 4x4 taps per output texel when shrinking, a single nearest tap when enlarging so texels stay sharp
#if SOURCE_DIM == DIM_CUBE
    const float2 layoutSize = cubeLayout == LAYOUT_CROSS ? float2(4.0f, 3.0f) : (cubeLayout == LAYOUT_LATLONG ? float2(4.0f, 2.0f) : float2(1.0f, 1.0f));
    const float2 footprint = layoutSize * float2(srcSize) / float2(dstSize);
#else
    const float2 footprint = float2(srcSize) / float2(dstSize);
#endif
    const uint2 taps = clamp(uint2(ceil(footprint)), 1u, 4u);

    float3 sum = 0.0f;
    uint valid = 0;

    for (uint y = 0; y < taps.y; y++)
    {
        for (uint x = 0; x < taps.x; x++)
        {
            const float2 position = float2(threadID.xy) + (float2(x, y) + 0.5f) / float2(taps);

#if SOURCE_DIM == DIM_CUBE
            float3 direction;
            if (!CubeDirection(position / float2(dstSize), direction)) continue;
            sum += MapToDisplay(SelectChannels(SampleDirection(direction)));
#else
            const uint2 texel = min(uint2(position * footprint), srcSize - 1);
            sum += MapToDisplay(SelectChannels(LoadTexel(texel)));
#endif
            valid++;
        }
    }

    // Alpha is 1 except for the empty cells of the cube cross, so ImGui shows the panel behind them
    const float coverage = float(valid) / float(taps.x * taps.y);
    Output[threadID.xy] = float4(valid > 0 ? sum / float(valid) : float3(0.0f, 0.0f, 0.0f), coverage);
}

// Shared by TexturePreview.slang and TexturePreviewRange.slang, SOURCE_DIM picks the view type of the source
#define DIM_2D 0
#define DIM_2D_ARRAY 1
#define DIM_CUBE 2
#define DIM_3D 3

#ifndef SOURCE_DIM
#define SOURCE_DIM DIM_2D
#endif

#define FLAG_DEPTH 1
#define FLAG_GAMMA 2

#define LAYOUT_CROSS 0
#define LAYOUT_LATLONG 1
#define LAYOUT_FACE 2

static const float PI = 3.14159265f;

cbuffer RootConstant : register(b0)
{
    uint2 dstSize;
    uint2 srcSize; // Size of the mip, of one face for cubemaps
    uint mip;
    uint slice;
    uint channel; // 0 RGB, 1 R, 2 G, 3 B, 4 A
    uint channelCount;
    float rangeMin;
    float rangeScale; // Exposure divided by the range width
    uint flags;
    uint depthMode; // 0 raw, 1 linear, 2 log
    float nearPlane;
    float farPlane;
    uint cubeLayout;
    uint padding;
}

#if SOURCE_DIM == DIM_2D
Texture2D<float4> Source : register(t0);
#elif SOURCE_DIM == DIM_2D_ARRAY
Texture2DArray<float4> Source : register(t0);
#elif SOURCE_DIM == DIM_CUBE
TextureCube<float4> Source : register(t0);
#else
Texture3D<float4> Source : register(t0);
#endif

SamplerState PointSampler : register(s0);

#if SOURCE_DIM == DIM_CUBE
// D3D cubemap face addressing, uv in [0, 1]
float3 FaceDirection(uint face, float2 uv)
{
    const float2 p = uv * 2.0f - 1.0f;
    switch (face)
    {
    case 0: return float3(1.0f, -p.y, -p.x);
    case 1: return float3(-1.0f, -p.y, p.x);
    case 2: return float3(p.x, 1.0f, p.y);
    case 3: return float3(p.x, -1.0f, -p.y);
    case 4: return float3(p.x, -p.y, 1.0f);
    default: return float3(-p.x, -p.y, -1.0f);
    }
}

float4 SampleDirection(float3 direction)
{
    return Source.SampleLevel(PointSampler, direction, mip);
}
#else
float4 LoadTexel(uint2 texel)
{
#if SOURCE_DIM == DIM_2D
    return Source.Load(int3(texel, mip));
#else
    return Source.Load(int4(texel, slice, mip));
#endif
}
#endif

// Depth of the infinite projection is 1 - near / distance
float DepthValue(float depth)
{
    if (depthMode == 0) return depth;

    const float distance = depth >= 1.0f ? farPlane : nearPlane / max(1.0f - depth, 1e-7f);
    if (depthMode == 1) return distance;

    return log2(max(distance, 1e-7f) / nearPlane) / log2(farPlane / nearPlane);
}

// Grey modes return the same value in every component
float3 SelectChannels(float4 texel)
{
    if ((flags & FLAG_DEPTH) != 0) return DepthValue(texel.r).xxx;

    switch (channel)
    {
    case 1: return texel.rrr;
    case 2: return texel.ggg;
    case 3: return texel.bbb;
    case 4: return texel.aaa;
    default: break;
    }

    if (channelCount == 1) return texel.rrr;
    if (channelCount == 2) return float3(texel.rg, 0.0f);
    return texel.rgb;
}

// Components the range is measured over
uint ShownComponents()
{
    if ((flags & FLAG_DEPTH) != 0 || channel != 0) return 1;
    return min(channelCount, 3u);
}

#include "Helper/Common.slang"
#include "Helper/SceneData.slang"
#include "Helper/PbrFormulas.slang"
#include "ShadowInc.slang"
#include "Clustered/ClusterData.slang"
#include "Clustered/PointLightData.slang"

import DDGI.DDGIProbeData;
import DDGI.DDGISampling;

cbuffer Constants : register(b0)
{
    uint emissiveView;
    uint albedoView;
    uint normalView;
    uint depthView;
    uint4 shadowMapView;
    float biasValue;
    uint probeDataView;
};

ConstantBuffer<SceneCameraData> sceneCamera : register(b1);

cbuffer PbrData : register(b2)
{
    float4 lightDirection;
    float4 lightColorIntensity;
    uint debugViewMode;
    float lightCutoff; // Radiance below which a point light no longer contributes
    float2 screenDimensions;
}

cbuffer envData : register(b3)
{
    uint irradianceMapView;
    uint specularView;
    uint brdfView;
}

cbuffer shadowMapBuffer : register(b4)
{
    float4 lightDirectionIntensity;
    ColumnMajor lightSpaceViewProj[SHADOWMAP_CASCADES];
    float4 cascadeDistance;
    float4 cascadeSplitDepthRange;
};

Texture2D textures[4096] : register(t0, space0);
TextureCube cubeTextures[4096] : register(t0, space1);

StructuredBuffer<float4> probeIrradiance : register(t0, space2);

StructuredBuffer<PointLight> pointLights : register(t0, space3);
StructuredBuffer<Cluster> clusters : register(t0, space4);

SamplerState pointSampler : register(s0);
SamplerComparisonState shadowSampler : register(s1);
SamplerState gbufferSampler : register(s2);

struct VSOutput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

// Shadow map implementation inspired by https://learnopengl.com/Guest-Articles/2021/CSM and modified to work with my system
float ShadowCalculation(float3 worldSpaceFragPosition, float3 normal, out int shadowLayer)
{
    float4 viewSpacePosition = mul(sceneCamera.viewProjection, float4(worldSpaceFragPosition, 1.0f));

    float depthValue = abs(viewSpacePosition.z);

    int layer = -1;
    for (int i = 0; i < SHADOWMAP_CASCADES; ++i)
    {
        if (depthValue < cascadeDistance[i])
        {
            layer = i;
            break;
        }
    }

    if (layer == -1) { layer = SHADOWMAP_CASCADES - 1; }
    shadowLayer = layer;

    // Convert worldSpace to light space
    float4 lightSpacePosition = mul(lightSpaceViewProj[layer], float4(worldSpaceFragPosition, 1.0));

    // Perspective divide
    float3 projCoords = lightSpacePosition.xyz / lightSpacePosition.w;

    // Remap to 0, 1 range
    projCoords.xy = projCoords.xy * 0.5 + 0.5;
    projCoords.y = 1.0 - projCoords.y;

    // Fragment depth
    float currentDepth = projCoords.z;

    if (currentDepth > 1.0) { return 0.0; }

    if (projCoords.x < 0.0 || projCoords.x > 1.0 || projCoords.y < 0.0 || projCoords.y > 1.0) return 0.0;

    // Shadow bias
    float3 biasNormal = normalize(normal);
    // Offset by shadow position
    float depthRange = cascadeSplitDepthRange[layer];
    float bias = max((biasValue / depthRange) * (1.0 - dot(normal, -normalize(lightDirectionIntensity.xyz))), 0.005 / depthRange);

    float shadow = 0.0f;
    texture2D shadowMap = textures[NonUniformResourceIndex(shadowMapView[layer])];

    uint2 textureSize = uint2(0, 0);
    shadowMap.GetDimensions(textureSize.x, textureSize.y);

    float2 texelSize = 1.0 / float2(textureSize);
    for (int x = -1; x <= 1; ++x)
    {
        for (int y = -1; y <= 1; ++y)
        {
            shadow += shadowMap.SampleCmpLevelZero(shadowSampler, projCoords.xy + float2(x, y) * texelSize, currentDepth - bias);
        }
    }
    shadow /= 9.0;

    return shadow;
}

[shader("fragment")]
float4 main(VSOutput input) : SV_TARGET0
{
    float4 albedo = float4(0);
    if (albedoView != 0) albedo = textures[albedoView].Sample(gbufferSampler, input.uv);

    float4 normal = float4(0);
    if (normalView != 0)
    {
        normal = textures[normalView].Sample(gbufferSampler, input.uv);
        // normal.y = -normal.y; // flip y
    }

    float4 emissive = float4(0);
    if (emissiveView != 0) emissive = textures[emissiveView].Sample(gbufferSampler, input.uv);

    // srgb to linear
    albedo.rgb = pow(albedo.rgb, float3(2.2f));
    emissive.rgb = pow(emissive.rgb, float3(2.2f));

    float roughness = albedo.a;
    float metallic = normal.a;
    float ao = emissive.a;
    if (ao > 1.0f) ao = 1.0f;

    // SSS and translucency
    float thickness = normal.b;

    // Reconstruct the position from the depth
    float3 positionNDC =
        float3(input.uv.x * 2.0 - 1.0, 1.0 - input.uv.y * 2.0, textures[depthView].Sample(gbufferSampler, input.uv).x);

    float3 positionWS = RestorePositionWS(positionNDC, sceneCamera.inverseProjection, sceneCamera.inverseView).xyz;

    float3 color = float3(0.0f, 0.0f, 0.0f);

    // shading setup
    float3 N = OctDecode(normal.xy);
    float3 V = normalize(sceneCamera.position.xyz - positionWS);
    float3 R = reflect(-V, N);

    float3 F0 = float3(0.04f, 0.04f, 0.04f);
    F0 = lerp(F0, albedo.rgb, metallic);

    float ndotv = max(dot(N, V), 0.0f);

    // Directional light
    float3 L = -normalize(lightDirectionIntensity.xyz);
    float3 Lo = EvaluateDirectBRDF(N, V, L, albedo.rgb, F0, roughness, metallic) * lightColorIntensity.rgb *
                lightColorIntensity.a;

    float3 pointLo = float3(0, 0, 0);
    // Point lights, only the ones that were assigned to the cluster this pixel is in
    float viewDepth = mul(sceneCamera.view, float4(positionWS, 1.0f)).z;

    // Get cluster index depending on cell
    uint clusterIndex = GetClusterIndex(
        input.position.xy, viewDepth, screenDimensions, sceneCamera.nearFarFovAspect.x, sceneCamera.nearFarFovAspect.y);
    uint lightCount = clusters[clusterIndex].count;

    for (uint i = 0; i < lightCount; i++)
    {
        PointLight light = pointLights[clusters[clusterIndex].lightIndices[i]];

        float3 pL = light.lightPosition.xyz - positionWS;
        float distance = length(pL);
        pL = normalize(pL);

        float attenuation = GetLightAttenuation(light, distance, lightCutoff);

        pointLo += EvaluateDirectBRDF(N, V, pL, albedo.rgb, F0, roughness, metallic) * light.colorIntensity.rgb * attenuation;
    }

    float3 ddgiIrradiance = float3(0.0f, 0.0f, 0.0f);
    float3 irradiance = float3(0.0f, 0.0f, 0.0f);

    if (probeDataView != INVALID_HEAP_INDEX)
    {
        DDGIProbeData probeData = GetDDGIProbeData(probeDataView);
        float4 ddgi = SampleDDGIIrradiance(probeData, pointSampler, positionWS, N, V);
        ddgiIrradiance = ddgi.rgb * probeData.intensity;
        irradiance = ddgiIrradiance / PI;

        // Fall back to the sky outside the cascades
        float uncovered = 1.0f - ddgi.a;
        if (uncovered > 0.0f && irradianceMapView > 0)
        {
            irradiance += uncovered * cubeTextures[irradianceMapView].Sample(pointSampler, N).rgb;
        }
    }
    else if (irradianceMapView > 0)
    {
        irradiance = cubeTextures[irradianceMapView].Sample(pointSampler, N).rgb;
    }
    else
    {
        irradiance = float3(0.2f, 0.2f, 0.2f);
    }

    float3 iblF = FresnelSchlickRough(ndotv, F0, roughness);
    float3 iblkS = iblF;
    float3 iblkD = 1.0 - iblkS;
    iblkD *= 1.0f - metallic;

    // Precomputed specular reflection
    const float maxLod = 4.0f;
    float3 prefilteredReflection = float3(0.0f);
    if (specularView > 0) prefilteredReflection = cubeTextures[specularView].SampleLevel(pointSampler, R, roughness * maxLod).rgb;

    float2 envBrdf = float2(1.0f, 0.0f);
    if (brdfView > 0) envBrdf = textures[brdfView].Sample(pointSampler, float2(ndotv, roughness)).rg;

    // envBrdf = max(envBrdf, 0.0f);

    float3 specularIBL = float3(0.0f);
        //prefilteredReflection * iblF; //(iblF * envBrdf.x + envBrdf.y); // Temporary disabled because the brdf is not correct

    float3 diffuse = albedo.rgb * irradiance;

    // Translucency
    float wrap = 0.5f;

    // Wrap the diffuse
    float NdotL = (dot(N, L) + wrap) / (1.0f + wrap);
    float scatterDiffuse = max(0.0f, NdotL);

    // TODO modify it so it is physically accurate
    const float distortion = 0.4f;
    float3 backScatter = normalize(L + N * distortion);

    const float p = 4.0f;
    float vDotBS = pow(saturate(dot(V, -backScatter)), p);

    float falloff = 1.3;
    float translucencyMask = (scatterDiffuse + vDotBS) * thickness;

    float3 backFaceIrradiance = float3(0.0f);
    if (irradianceMapView > 0)
        irradiance = cubeTextures[irradianceMapView].Sample(pointSampler, N).rgb;
    else { irradiance = float3(0.2f, 0.2f, 0.2f); }

    float3 scatterColor = float3(0.0f);
    if (thickness > 0) scatterColor = translucencyMask * float3(0.3f, 0.7f, 0.1f) * backFaceIrradiance;

    float3 ambient = (iblkD * diffuse + specularIBL + scatterColor) * ao;

    int debugShadow = 0;
    float shadow = ShadowCalculation(positionWS, N, debugShadow);
    color = shadow * Lo + pointLo + ambient + emissive.rgb;

    // Cascade debugging
    // switch (debugShadow)
    //{
    // case 0:
    //     return float4(1, 0, 0, 1);
    // case 1:
    //     return float4(0, 1, 0, 1);
    // case 2:
    //     return float4(0, 0, 1, 1);
    // case 3:
    //     return float4(1, 1, 0, 1);
    // }

    switch (debugViewMode)
    {
    case 0:
        return float4(color, 1.0f);
    case 1:
        return float4(float3(1.0 - shadow), 1.0f);
    case 2:
        return float4(N.xyz, 1.0f);
    case 3:
        return float4(shadow * Lo + pointLo + albedo.rgb + emissive.rgb, 1.0f);
    case 4:
        return float4(shadow * Lo + pointLo + ((iblkD * (albedo.rgb * cubeTextures[irradianceMapView].Sample(pointSampler, N).rgb) + specularIBL + scatterColor) * ao) + emissive.rgb, 1.0f);
    case 5:
        return float4(ddgiIrradiance, 1.0f);
    case 6:
        return float4(float3(positionNDC.z), 1.0f);
    case 7:
    {
        // Red means a full cluster
        if (lightCount >= MAX_LIGHTS_PER_CLUSTER) return float4(1.0f, 0.0f, 0.0f, 1.0f);

        // Black is no lights, then blue to green to yellow for more lights
        float heat = saturate(lightCount / 16.0f);
        float3 heatColor = heat < 0.5f ? lerp(float3(0.0f, 0.1f, 1.0f), float3(0.0f, 1.0f, 0.1f), heat * 2.0f)
                                       : lerp(float3(0.0f, 1.0f, 0.1f), float3(1.0f, 1.0f, 0.0f), heat * 2.0f - 1.0f);
        return float4(lightCount > 0 ? heatColor : float3(0.0f), 1.0f);
    }
    }

    return float4(color, 1.0f);
}

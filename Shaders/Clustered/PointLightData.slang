#pragma once

struct PointLight
{
    float4 colorIntensity; // rgb = color, w = intensity
    float4 lightPosition;  // World space
};

// Point lights fall off with intensity / distance^2
float GetLightRadius(PointLight light, float lightCutoff)
{
    float3 color = light.colorIntensity.rgb;
    float peak = max(color.r, max(color.g, color.b)) * light.colorIntensity.w;
    return sqrt(max(peak, 0.0) / lightCutoff);
}

// Inverse square falloff that smoothly reaches zero at the radius. Without this a light would still be visible at its
// radius, and clusters that did not get the light would show up as hard edges.
float GetLightAttenuation(PointLight light, float distance, float lightCutoff)
{
    float radius = GetLightRadius(light, lightCutoff);
    if (distance >= radius) return 0.0;

    float ratio = distance / radius;
    float window = saturate(1.0 - ratio * ratio * ratio * ratio);
    return light.colorIntensity.w / max(distance * distance, 0.0001) * window * window;
}

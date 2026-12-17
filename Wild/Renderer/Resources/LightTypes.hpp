#pragma once

// Radiance below which a point light no longer contributes, lower values give the lights a larger radius.
// The light assignment and everything that shades with point lights have to use the same value.
constexpr float POINT_LIGHT_CUTOFF = 0.05f;

struct DirectionalLight
{
    glm::vec4 colorIntensity{}; // w component stores intensity
    glm::vec3 direction{};
};

struct PointLight
{
    glm::vec4 colorIntensity{}; // w component stores intensity
    glm::vec3 position{};
};

// Moves a light around a fixed point, every axis swings on its own so the path does not look like a circle
struct LightMovement
{
    glm::vec3 center{};
    glm::vec3 range{}; // Largest distance from the center per axis
    glm::vec3 speed{}; // Radians per second per axis
    glm::vec3 phase{}; // Keeps the lights from moving in sync
    float time{};
};

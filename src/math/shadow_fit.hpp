#pragma once

#include "math/aabb.hpp"

#include <glm/glm.hpp>

struct DirectionalShadowFit {
    glm::mat4 lightViewProjection{ 1.0F };
    float worldTexelSize = 0.0F;
};

// Fits an orthographic light-space projection around the scene bounds for a directional light
// (lightDirection is the direction the light travels, from light towards the scene).
DirectionalShadowFit fitDirectionalShadowMap(
        const glm::vec3& lightDirection, const Aabb& sceneBounds, uint32_t shadowMapResolution);

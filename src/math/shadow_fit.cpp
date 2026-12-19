#include "math/shadow_fit.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <limits>

DirectionalShadowFit fitDirectionalShadowMap(
        const glm::vec3& lightDirection, const Aabb& sceneBounds, uint32_t shadowMapResolution) {
    const glm::vec3 direction = glm::normalize(lightDirection);
    const glm::vec3 center = sceneBounds.center();
    const float radius = std::max(sceneBounds.radius(), 0.001F);

    const glm::vec3 up = std::abs(direction.y) > 0.99F ? glm::vec3(0.0F, 0.0F, 1.0F) : glm::vec3(0.0F, 1.0F, 0.0F);
    const glm::vec3 lightPosition = center - direction * (radius * 2.0F + 1.0F);
    const glm::mat4 lightView = glm::lookAtRH(lightPosition, center, up);

    const std::array<glm::vec3, 8> corners = {
        glm::vec3(sceneBounds.min.x, sceneBounds.min.y, sceneBounds.min.z),
        glm::vec3(sceneBounds.max.x, sceneBounds.min.y, sceneBounds.min.z),
        glm::vec3(sceneBounds.min.x, sceneBounds.max.y, sceneBounds.min.z),
        glm::vec3(sceneBounds.max.x, sceneBounds.max.y, sceneBounds.min.z),
        glm::vec3(sceneBounds.min.x, sceneBounds.min.y, sceneBounds.max.z),
        glm::vec3(sceneBounds.max.x, sceneBounds.min.y, sceneBounds.max.z),
        glm::vec3(sceneBounds.min.x, sceneBounds.max.y, sceneBounds.max.z),
        glm::vec3(sceneBounds.max.x, sceneBounds.max.y, sceneBounds.max.z),
    };

    float minX = std::numeric_limits<float>::max();
    float maxX = std::numeric_limits<float>::lowest();
    float minY = std::numeric_limits<float>::max();
    float maxY = std::numeric_limits<float>::lowest();
    float minZ = std::numeric_limits<float>::max();
    float maxZ = std::numeric_limits<float>::lowest();

    for (const glm::vec3& corner : corners) {
        const glm::vec3 viewPos(lightView * glm::vec4(corner, 1.0F));
        minX = std::min(minX, viewPos.x);
        maxX = std::max(maxX, viewPos.x);
        minY = std::min(minY, viewPos.y);
        maxY = std::max(maxY, viewPos.y);
        minZ = std::min(minZ, viewPos.z);
        maxZ = std::max(maxZ, viewPos.z);
    }

    const float pad = std::max((maxX - minX), (maxY - minY)) * 0.02F + 0.05F;
    // View space looks down -Z, so the closest surface has the largest (least negative) Z.
    const float zNear = std::max(0.01F, -maxZ - 0.1F);
    const float zFar = std::max(zNear + 0.1F, -minZ + 0.1F);

    DirectionalShadowFit fit;
    const glm::mat4 lightProjection = glm::orthoRH_ZO(minX - pad, maxX + pad, minY - pad, maxY + pad, zNear, zFar);
    fit.lightViewProjection = lightProjection * lightView;
    fit.worldTexelSize = std::max(maxX - minX + 2.0F * pad, maxY - minY + 2.0F * pad) /
            static_cast<float>(std::max(shadowMapResolution, 1U));
    return fit;
}

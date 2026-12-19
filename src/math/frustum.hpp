#pragma once

#include <glm/glm.hpp>

#include <array>

// Six inward-facing clip planes extracted from a view-projection matrix. Supports Vulkan
// 0..1 depth (ZO) and perspective or orthographic projections.
struct Frustum {
    std::array<glm::vec4, 6> planes{}; // dot(n, p) + w >= 0 means inside

    static Frustum fromViewProjection(const glm::mat4& viewProjection);
    bool intersectsAabb(const glm::vec3& min, const glm::vec3& max) const;
    bool intersectsSphere(const glm::vec3& center, float radius) const;
};

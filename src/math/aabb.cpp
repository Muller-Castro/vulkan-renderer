#include "math/aabb.hpp"

#include <algorithm>
#include <array>

Aabb Aabb::fromPoints(std::span<const glm::vec3> points) {
    Aabb bounds;
    for (const glm::vec3& point : points) {
        bounds.min = glm::min(bounds.min, point);
        bounds.max = glm::max(bounds.max, point);
    }
    return bounds;
}

Aabb Aabb::transformed(const glm::mat4& transform) const {
    const std::array<glm::vec3, 8> corners = {
        glm::vec3(min.x, min.y, min.z),
        glm::vec3(max.x, min.y, min.z),
        glm::vec3(min.x, max.y, min.z),
        glm::vec3(max.x, max.y, min.z),
        glm::vec3(min.x, min.y, max.z),
        glm::vec3(max.x, min.y, max.z),
        glm::vec3(min.x, max.y, max.z),
        glm::vec3(max.x, max.y, max.z),
    };
    std::array<glm::vec3, 8> transformedCorner{};
    for (size_t i = 0; i < corners.size(); ++i) {
        transformedCorner[i] = glm::vec3(transform * glm::vec4(corners[i], 1.0F));
    }
    return fromPoints(transformedCorner);
}

Aabb Aabb::merged(const Aabb& other) const {
    return Aabb{ glm::min(min, other.min), glm::max(max, other.max) };
}

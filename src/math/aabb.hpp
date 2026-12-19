#pragma once

#include <glm/glm.hpp>

#include <limits>
#include <span>

struct Aabb {
    glm::vec3 min{ std::numeric_limits<float>::max() };
    glm::vec3 max{ std::numeric_limits<float>::lowest() };

    static Aabb fromPoints(std::span<const glm::vec3> points);
    static Aabb fromMinMax(const glm::vec3& minPoint, const glm::vec3& maxPoint) { return Aabb{ minPoint, maxPoint }; }

    bool valid() const { return min.x <= max.x && min.y <= max.y && min.z <= max.z; }
    glm::vec3 center() const { return (min + max) * 0.5F; }
    glm::vec3 extent() const { return max - min; }
    float radius() const { return glm::length(extent()) * 0.5F; }

    Aabb transformed(const glm::mat4& transform) const;
    Aabb merged(const Aabb& other) const;
};

#pragma once

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

// Right-handed camera using Vulkan clip conventions: depth range 0..1 (ZO) and a Y-flipped
// projection so world +Y appears up in Vulkan framebuffer coordinates (row 0 at the top).
struct Camera {
    glm::vec3 position{ 0.0F, 1.5F, 5.0F };
    glm::vec3 target{ 0.0F, 0.0F, 0.0F };
    glm::vec3 up{ 0.0F, 1.0F, 0.0F };
    float fovY = glm::radians(60.0F);
    float nearPlane = 0.1F;
    float farPlane = 200.0F;
    float aspect = 16.0F / 9.0F;

    glm::vec3 forward() const { return glm::normalize(target - position); }
    glm::vec3 right() const { return glm::normalize(glm::cross(forward(), up)); }
    glm::mat4 view() const { return glm::lookAtRH(position, target, up); }
    glm::mat4 projection() const;
    glm::mat4 viewProjection() const { return projection() * view(); }
};

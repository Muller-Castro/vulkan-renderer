#include "math/camera.hpp"

glm::mat4 Camera::projection() const {
    glm::mat4 projection = glm::perspectiveRH_ZO(fovY, aspect, nearPlane, farPlane);
    projection[1][1] *= -1.0F;
    return projection;
}

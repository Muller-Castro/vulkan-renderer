#include "math/frustum.hpp"

namespace {

glm::vec4 makePlane(const glm::vec4& coefficients) {
    const float length = glm::length(glm::vec3(coefficients));
    if (length > 0.0F) {
        return coefficients / length;
    }
    return coefficients;
}

glm::vec4 row(const glm::mat4& matrix, int index) {
    return glm::vec4(matrix[0][index], matrix[1][index], matrix[2][index], matrix[3][index]);
}

} // namespace

Frustum Frustum::fromViewProjection(const glm::mat4& viewProjection) {
    const glm::vec4 row0 = row(viewProjection, 0);
    const glm::vec4 row1 = row(viewProjection, 1);
    const glm::vec4 row2 = row(viewProjection, 2);
    const glm::vec4 row3 = row(viewProjection, 3);

    Frustum frustum;
    frustum.planes[0] = makePlane(row3 + row0); // left:   x_clip >= -w
    frustum.planes[1] = makePlane(row3 - row0); // right:  x_clip <=  w
    frustum.planes[2] = makePlane(row3 + row1); // bottom: y_clip >= -w
    frustum.planes[3] = makePlane(row3 - row1); // top:    y_clip <=  w
    frustum.planes[4] = makePlane(row2); // near:   z_clip >= 0 (Vulkan 0..1 depth)
    frustum.planes[5] = makePlane(row3 - row2); // far:    z_clip <= w
    return frustum;
}

bool Frustum::intersectsAabb(const glm::vec3& min, const glm::vec3& max) const {
    for (const glm::vec4& plane : planes) {
        const glm::vec3 normal(plane);
        const glm::vec3 positiveVertex(
                normal.x >= 0.0F ? max.x : min.x, normal.y >= 0.0F ? max.y : min.y, normal.z >= 0.0F ? max.z : min.z);
        if (glm::dot(normal, positiveVertex) + plane.w < 0.0F) {
            return false;
        }
    }
    return true;
}

bool Frustum::intersectsSphere(const glm::vec3& center, float radius) const {
    for (const glm::vec4& plane : planes) {
        if (glm::dot(glm::vec3(plane), center) + plane.w < -radius) {
            return false;
        }
    }
    return true;
}

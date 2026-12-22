#include "test_framework.hpp"

#include "math/aabb.hpp"
#include "math/camera.hpp"
#include "math/frustum.hpp"
#include "math/shadow_fit.hpp"

#include <glm/glm.hpp>

namespace {

glm::vec4 project(const glm::mat4& matrix, const glm::vec3& point) {
    const glm::vec4 clip = matrix * glm::vec4(point, 1.0F);
    return clip / clip.w;
}

} // namespace

TEST_CASE(camera_vulkan_clip_conventions) {
    Camera camera;
    camera.position = { 0.0F, 0.0F, 5.0F };
    camera.target = { 0.0F, 0.0F, 0.0F };
    camera.up = { 0.0F, 1.0F, 0.0F };
    camera.fovY = glm::radians(90.0F);
    camera.nearPlane = 1.0F;
    camera.farPlane = 10.0F;
    camera.aspect = 1.0F;

    const glm::mat4 viewProjection = camera.viewProjection();

    const glm::vec4 center = project(viewProjection, { 0.0F, 0.0F, 0.0F });
    CHECK_NEAR(center.x, 0.0, 1e-5);
    CHECK_NEAR(center.y, 0.0, 1e-5);

    // Vulkan depth range 0..1: near plane maps to z=0, far plane maps to z=1.
    const glm::vec4 nearPoint = project(viewProjection, { 0.0F, 0.0F, camera.position.z - camera.nearPlane });
    const glm::vec4 farPoint = project(viewProjection, { 0.0F, 0.0F, camera.position.z - camera.farPlane });
    CHECK_NEAR(nearPoint.z, 0.0, 1e-4);
    CHECK_NEAR(farPoint.z, 1.0, 1e-4);

    // Y-flipped projection: world +Y maps to negative NDC Y (top of the framebuffer).
    const glm::vec4 above = project(viewProjection, { 0.0F, 1.0F, 0.0F });
    const glm::vec4 right = project(viewProjection, { 1.0F, 0.0F, 0.0F });
    CHECK(above.y < 0.0F);
    CHECK(right.x > 0.0F);
}

TEST_CASE(frustum_extraction_and_intersection) {
    Camera camera;
    camera.position = { 0.0F, 0.0F, 5.0F };
    camera.target = { 0.0F, 0.0F, 0.0F };
    camera.fovY = glm::radians(90.0F);
    camera.nearPlane = 1.0F;
    camera.farPlane = 10.0F;
    camera.aspect = 1.0F;

    const Frustum frustum = Frustum::fromViewProjection(camera.viewProjection());

    CHECK(frustum.intersectsSphere({ 0.0F, 0.0F, 0.0F }, 0.1F));
    CHECK(frustum.intersectsAabb({ -0.5F, -0.5F, -0.5F }, { 0.5F, 0.5F, 0.5F }));

    // Behind the camera.
    CHECK(!frustum.intersectsSphere({ 0.0F, 0.0F, 8.0F }, 0.5F));
    // Beyond the far plane.
    CHECK(!frustum.intersectsSphere({ 0.0F, 0.0F, -8.0F }, 0.5F));
    // Far to the side.
    CHECK(!frustum.intersectsSphere({ 50.0F, 0.0F, 0.0F }, 0.5F));
    CHECK(!frustum.intersectsAabb({ 40.0F, 40.0F, 0.0F }, { 50.0F, 50.0F, 1.0F }));

    // AABB partially overlapping the frustum should still intersect.
    CHECK(frustum.intersectsAabb({ 0.8F, 0.8F, 0.0F }, { 2.0F, 2.0F, 0.5F }));
}

TEST_CASE(aabb_transform_and_merge) {
    const Aabb unit = Aabb::fromMinMax({ -1.0F, -1.0F, -1.0F }, { 1.0F, 1.0F, 1.0F });
    const glm::mat4 transform = glm::translate(glm::mat4(1.0F), glm::vec3(5.0F, 0.0F, 0.0F)) *
            glm::scale(glm::mat4(1.0F), glm::vec3(2.0F, 1.0F, 3.0F));
    const Aabb transformed = unit.transformed(transform);
    CHECK_NEAR(transformed.min.x, 3.0, 1e-5);
    CHECK_NEAR(transformed.max.x, 7.0, 1e-5);
    CHECK_NEAR(transformed.min.y, -1.0, 1e-5);
    CHECK_NEAR(transformed.max.y, 1.0, 1e-5);
    CHECK_NEAR(transformed.min.z, -3.0, 1e-5);
    CHECK_NEAR(transformed.max.z, 3.0, 1e-5);
    CHECK_NEAR(transformed.center().x, 5.0, 1e-5);

    const Aabb merged = unit.merged(transformed);
    CHECK_NEAR(merged.min.x, -1.0, 1e-5);
    CHECK_NEAR(merged.max.x, 7.0, 1e-5);
}

TEST_CASE(directional_shadow_fit_frustum_culls_outside_bounds) {
    const Aabb shadowBounds = Aabb::fromMinMax({ -32.0F, 0.0F, -32.0F }, { 32.0F, 6.5F, 32.0F });
    const DirectionalShadowFit fit = fitDirectionalShadowMap({ -0.45F, -1.0F, -0.35F }, shadowBounds, 2048);
    const Frustum shadowFrustum = Frustum::fromViewProjection(fit.lightViewProjection);

    CHECK(shadowFrustum.intersectsSphere(shadowBounds.center(), 1.0F));

    bool cornersInside = true;
    for (float x : { shadowBounds.min.x, shadowBounds.max.x }) {
        for (float y : { shadowBounds.min.y, shadowBounds.max.y }) {
            for (float z : { shadowBounds.min.z, shadowBounds.max.z }) {
                const glm::vec4 ndc = project(fit.lightViewProjection, { x, y, z });
                if (ndc.x < -1.0F || ndc.x > 1.0F || ndc.y < -1.0F || ndc.y > 1.0F || ndc.z < 0.0F || ndc.z > 1.0F) {
                    cornersInside = false;
                }
            }
        }
    }
    CHECK(cornersInside);

    // Background casters outside the shadowed arena (as in the wide preset) are rejected.
    CHECK(!shadowFrustum.intersectsSphere({ 80.0F, 1.0F, 0.0F }, 0.5F));
    CHECK(!shadowFrustum.intersectsSphere({ 0.0F, 1.0F, 80.0F }, 0.5F));
    CHECK(!shadowFrustum.intersectsSphere({ 0.0F, 60.0F, 0.0F }, 0.5F));
}

TEST_CASE(directional_shadow_fit_covers_scene) {
    const Aabb bounds = Aabb::fromMinMax({ -5.0F, 0.0F, -5.0F }, { 5.0F, 4.0F, 5.0F });
    const glm::vec3 lightDirection = glm::normalize(glm::vec3(-0.5F, -1.0F, -0.3F));
    const DirectionalShadowFit fit = fitDirectionalShadowMap(lightDirection, bounds, 2048);
    CHECK(fit.worldTexelSize > 0.0F);

    for (int ix = 0; ix < 2; ++ix) {
        for (int iy = 0; iy < 2; ++iy) {
            for (int iz = 0; iz < 2; ++iz) {
                const glm::vec3 corner(ix ? bounds.max.x : bounds.min.x, iy ? bounds.max.y : bounds.min.y,
                        iz ? bounds.max.z : bounds.min.z);
                const glm::vec4 clip = fit.lightViewProjection * glm::vec4(corner, 1.0F);
                const float ndcX = clip.x / clip.w;
                const float ndcY = clip.y / clip.w;
                const float ndcZ = clip.z / clip.w;
                CHECK(ndcX >= -1.0001F && ndcX <= 1.0001F);
                CHECK(ndcY >= -1.0001F && ndcY <= 1.0001F);
                CHECK(ndcZ >= -0.0001F && ndcZ <= 1.0001F);
            }
        }
    }
}

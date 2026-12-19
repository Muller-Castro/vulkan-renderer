#include "scene/mesh.hpp"

#include <glm/gtc/constants.hpp>

#include <cmath>

void MeshData::updateBounds() {
    Aabb computed{};
    for (const Vertex& vertex : vertices) {
        computed.min = glm::min(computed.min, vertex.position);
        computed.max = glm::max(computed.max, vertex.position);
    }
    bounds = computed;
}

namespace {

void addQuad(MeshData& mesh, const glm::vec3& origin, const glm::vec3& uAxis, const glm::vec3& vAxis,
        const glm::vec3& normal, float uRepeat, float vRepeat) {
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
    const glm::vec3 p0 = origin;
    const glm::vec3 p1 = origin + uAxis;
    const glm::vec3 p2 = origin + uAxis + vAxis;
    const glm::vec3 p3 = origin + vAxis;
    mesh.vertices.push_back({ p0, normal, { 0.0F, 0.0F } });
    mesh.vertices.push_back({ p1, normal, { uRepeat, 0.0F } });
    mesh.vertices.push_back({ p2, normal, { uRepeat, vRepeat } });
    mesh.vertices.push_back({ p3, normal, { 0.0F, vRepeat } });
    mesh.indices.insert(mesh.indices.end(), { base, base + 1, base + 2, base, base + 2, base + 3 });
}

} // namespace

MeshData makePlane(float width, float depth, float uvTiles) {
    MeshData mesh;
    const float halfW = width * 0.5F;
    const float halfD = depth * 0.5F;
    // u = +X, v = -Z so cross(u, v) points +Y (outward normal).
    addQuad(mesh, { -halfW, 0.0F, halfD }, { width, 0.0F, 0.0F }, { 0.0F, 0.0F, -depth }, { 0.0F, 1.0F, 0.0F }, uvTiles,
            uvTiles);
    mesh.updateBounds();
    return mesh;
}

MeshData makeCube() {
    MeshData mesh;
    addQuad(mesh, { -0.5F, -0.5F, 0.5F }, { 1.0F, 0.0F, 0.0F }, { 0.0F, 1.0F, 0.0F }, { 0.0F, 0.0F, 1.0F }, 1.0F, 1.0F);
    addQuad(mesh, { 0.5F, -0.5F, -0.5F }, { -1.0F, 0.0F, 0.0F }, { 0.0F, 1.0F, 0.0F }, { 0.0F, 0.0F, -1.0F }, 1.0F,
            1.0F);
    addQuad(mesh, { 0.5F, -0.5F, 0.5F }, { 0.0F, 0.0F, -1.0F }, { 0.0F, 1.0F, 0.0F }, { 1.0F, 0.0F, 0.0F }, 1.0F, 1.0F);
    addQuad(mesh, { -0.5F, -0.5F, -0.5F }, { 0.0F, 0.0F, 1.0F }, { 0.0F, 1.0F, 0.0F }, { -1.0F, 0.0F, 0.0F }, 1.0F,
            1.0F);
    addQuad(mesh, { -0.5F, 0.5F, 0.5F }, { 1.0F, 0.0F, 0.0F }, { 0.0F, 0.0F, -1.0F }, { 0.0F, 1.0F, 0.0F }, 1.0F, 1.0F);
    addQuad(mesh, { -0.5F, -0.5F, -0.5F }, { 1.0F, 0.0F, 0.0F }, { 0.0F, 0.0F, 1.0F }, { 0.0F, -1.0F, 0.0F }, 1.0F,
            1.0F);
    mesh.updateBounds();
    return mesh;
}

MeshData makeSphere(float radius, uint32_t segments, uint32_t rings) {
    MeshData mesh;
    for (uint32_t ring = 0; ring <= rings; ++ring) {
        const float v = static_cast<float>(ring) / static_cast<float>(rings);
        const float theta = v * glm::pi<float>();
        const float sinTheta = std::sin(theta);
        const float cosTheta = std::cos(theta);
        for (uint32_t segment = 0; segment <= segments; ++segment) {
            const float u = static_cast<float>(segment) / static_cast<float>(segments);
            const float phi = u * glm::two_pi<float>();
            const glm::vec3 normal(sinTheta * std::cos(phi), cosTheta, sinTheta * std::sin(phi));
            mesh.vertices.push_back({ normal * radius, normal, { u, v } });
        }
    }
    const uint32_t stride = segments + 1;
    for (uint32_t ring = 0; ring < rings; ++ring) {
        for (uint32_t segment = 0; segment < segments; ++segment) {
            const uint32_t a = ring * stride + segment;
            const uint32_t b = a + stride;
            mesh.indices.insert(mesh.indices.end(), { a, a + 1, b, a + 1, b + 1, b });
        }
    }
    mesh.updateBounds();
    return mesh;
}

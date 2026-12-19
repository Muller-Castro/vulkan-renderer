#pragma once

#include "math/aabb.hpp"
#include "scene/gpu_types.hpp"

#include <cstdint>
#include <vector>

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    Aabb bounds;

    void updateBounds();
};

MeshData makePlane(float width, float depth, float uvTiles);
MeshData makeCube();
MeshData makeSphere(float radius, uint32_t segments, uint32_t rings);

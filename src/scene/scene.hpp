#pragma once

#include "math/aabb.hpp"
#include "math/camera.hpp"
#include "scene/gpu_types.hpp"
#include "scene/procedural_textures.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

struct SceneBuildOptions {
    int instancesOverride = -1;
};

// CPU-side scene: merged geometry, mesh ranges, instances grouped by mesh, materials, lights,
// textures and lighting/camera defaults. The renderer uploads this into GPU buffers once.
struct Scene {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<MeshInfo> meshes;
    std::vector<InstanceData> instances;
    std::vector<MaterialData> materials;
    std::vector<PointLight> lights;
    std::vector<TextureData> textures;

    Camera camera;
    glm::vec3 lightDirection{ -0.45F, -1.0F, -0.35F }; // direction the light travels
    glm::vec3 lightColor{ 1.0F, 0.95F, 0.86F };
    float lightIntensity = 3.6F;
    glm::vec3 ambientColor{ 0.055F, 0.07F, 0.10F };
    float exposure = 1.1F;
    Aabb bounds;
};

Scene buildDemoScene(const SceneBuildOptions& options);

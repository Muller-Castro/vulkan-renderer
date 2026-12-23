#include "scene/scene.hpp"

#include "scene/gltf_loader.hpp"
#include "scene/mesh.hpp"
#include "util/log.hpp"
#include "util/platform.hpp"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace {

float hash01(uint32_t index, uint32_t seed) {
    uint32_t h = index * 2654435761u + seed * 40503u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    h *= 3266489917u;
    h ^= h >> 16;
    return static_cast<float>(h & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

uint32_t addMesh(Scene& scene, const MeshData& mesh) {
    const uint32_t baseVertex = static_cast<uint32_t>(scene.vertices.size());
    const uint32_t firstIndex = static_cast<uint32_t>(scene.indices.size());
    scene.vertices.insert(scene.vertices.end(), mesh.vertices.begin(), mesh.vertices.end());
    scene.indices.reserve(scene.indices.size() + mesh.indices.size());
    for (uint32_t index : mesh.indices) {
        scene.indices.push_back(baseVertex + index);
    }
    MeshInfo info;
    info.firstIndex = firstIndex;
    info.indexCount = static_cast<uint32_t>(mesh.indices.size());
    scene.meshes.push_back(info);
    return static_cast<uint32_t>(scene.meshes.size() - 1);
}

InstanceData makeInstance(
        const MeshData& mesh, uint32_t meshIndex, uint32_t materialIndex, const glm::mat4& transform) {
    InstanceData instance;
    instance.model = transform;
    instance.normalMatrix = glm::transpose(glm::inverse(transform));
    const Aabb worldBounds = mesh.bounds.transformed(transform);
    instance.bounds = glm::vec4(worldBounds.center(), worldBounds.radius());
    instance.meshIndex = meshIndex;
    instance.materialIndex = materialIndex;
    return instance;
}

glm::mat4 makeTransform(const glm::vec3& position, float yaw, const glm::vec3& scale) {
    return glm::translate(glm::mat4(1.0F), position) * glm::rotate(glm::mat4(1.0F), yaw, glm::vec3(0.0F, 1.0F, 0.0F)) *
            glm::scale(glm::mat4(1.0F), scale);
}

} // namespace

Scene buildDemoScene(const SceneBuildOptions& options) {
    const bool wide = options.preset == "wide";
    if (!wide && options.preset != "demo") {
        util::fatal("Unknown scene preset '{}' (available: demo, wide)", options.preset);
    }

    Scene scene;

    // Textures: 0..2 fallbacks, 3..5 ground, 6..8 metal, 9..11 robot.
    scene.textures.push_back(makeDefaultWhiteTexture());
    scene.textures.push_back(makeDefaultNormalTexture());
    scene.textures.push_back(makeDefaultOrmTexture());
    scene.textures.push_back(makeGroundAlbedoTexture());
    scene.textures.push_back(makeGroundNormalTexture());
    scene.textures.push_back(makeGroundOrmTexture());
    scene.textures.push_back(makeMetalAlbedoTexture());
    scene.textures.push_back(makeMetalNormalTexture());
    scene.textures.push_back(makeMetalOrmTexture());
    scene.textures.push_back(makeRobotAlbedoTexture());
    scene.textures.push_back(makeRobotNormalTexture());
    scene.textures.push_back(makeRobotOrmTexture());

    // Materials.
    MaterialData groundMaterial;
    groundMaterial.baseColorTex = 3;
    groundMaterial.normalTex = 4;
    groundMaterial.ormTex = 5;
    groundMaterial.metallicFactor = 1.0F;
    groundMaterial.roughnessFactor = 1.0F;
    groundMaterial.normalScale = 1.0F;
    groundMaterial.occlusionStrength = 1.0F;
    groundMaterial.flags = kMaterialFlagNormalMap;
    scene.materials.push_back(groundMaterial);

    MaterialData steelMaterial;
    steelMaterial.baseColorFactor = { 0.88F, 0.91F, 0.96F, 1.0F };
    steelMaterial.baseColorTex = 6;
    steelMaterial.normalTex = 7;
    steelMaterial.ormTex = 8;
    steelMaterial.metallicFactor = 1.0F;
    steelMaterial.roughnessFactor = 0.85F;
    steelMaterial.normalScale = 0.8F;
    steelMaterial.flags = kMaterialFlagNormalMap;
    scene.materials.push_back(steelMaterial);

    MaterialData goldMaterial;
    goldMaterial.baseColorFactor = { 1.0F, 0.72F, 0.32F, 1.0F };
    goldMaterial.baseColorTex = 6;
    goldMaterial.normalTex = 7;
    goldMaterial.ormTex = 8;
    goldMaterial.metallicFactor = 1.0F;
    goldMaterial.roughnessFactor = 0.5F;
    goldMaterial.normalScale = 0.4F;
    goldMaterial.flags = kMaterialFlagNormalMap;
    scene.materials.push_back(goldMaterial);

    MaterialData blueMaterial;
    blueMaterial.baseColorFactor = { 0.28F, 0.55F, 1.0F, 1.0F };
    blueMaterial.baseColorTex = 6;
    blueMaterial.normalTex = 7;
    blueMaterial.ormTex = 8;
    blueMaterial.metallicFactor = 1.0F;
    blueMaterial.roughnessFactor = 0.45F;
    blueMaterial.normalScale = 0.4F;
    blueMaterial.flags = kMaterialFlagNormalMap;
    scene.materials.push_back(blueMaterial);

    MaterialData robotMaterial;
    robotMaterial.baseColorTex = 9;
    robotMaterial.normalTex = 10;
    robotMaterial.ormTex = 11;
    robotMaterial.metallicFactor = 1.0F;
    robotMaterial.roughnessFactor = 0.7F;
    robotMaterial.normalScale = 0.9F;
    robotMaterial.occlusionStrength = 1.0F;
    robotMaterial.flags = kMaterialFlagNormalMap;
    scene.materials.push_back(robotMaterial);

    // Meshes. The wide preset uses a larger, higher-tiled ground so the extended instance
    // field still sits on the plane.
    std::vector<MeshData> meshData;
    meshData.push_back(wide ? makePlane(256.0F, 256.0F, 64.0F) : makePlane(64.0F, 64.0F, 16.0F));
    meshData.push_back(makeCube());
    meshData.push_back(makeSphere(1.0F, 32, 16));
    meshData.push_back(loadGltfMesh(util::resolveDataPath("assets/models/part_head.glb")));

    const uint32_t groundMesh = addMesh(scene, meshData[0]);
    const uint32_t cubeMesh = addMesh(scene, meshData[1]);
    const uint32_t sphereMesh = addMesh(scene, meshData[2]);
    const uint32_t robotMesh = addMesh(scene, meshData[3]);

    std::vector<std::vector<InstanceData>> grouped(scene.meshes.size());

    // Contact clearance keeps the bottom faces of boxes off the ground plane so they do not
    // z-fight with the floor underneath.
    constexpr float kGroundClearance = 0.02F;

    struct PedestalSpec {
        float x;
        float z;
    };
    constexpr uint32_t kPedestalCount = 4;
    constexpr float kPedestalOffset = 4.5F;
    constexpr float kPedestalScaleXZ = 1.4F;
    constexpr float kPedestalScaleY = 0.5F;
    constexpr float kPedestalHalfExtent = kPedestalScaleXZ * 0.5F;
    constexpr float kPedestalHalfHeight = kPedestalScaleY * 0.5F;
    constexpr std::array<PedestalSpec, kPedestalCount> kPedestals = { {
            { -kPedestalOffset, -kPedestalOffset },
            { -kPedestalOffset, kPedestalOffset },
            { kPedestalOffset, -kPedestalOffset },
            { kPedestalOffset, kPedestalOffset },
    } };
    const float pedestalCenterY = kPedestalHalfHeight + kGroundClearance;
    const float pedestalTopY = pedestalCenterY + kPedestalHalfHeight;

    // Ground.
    grouped[groundMesh].push_back(makeInstance(meshData[groundMesh], groundMesh, 0, glm::mat4(1.0F)));

    // Pillar ring (non-uniformly scaled cubes).
    constexpr uint32_t kPillarCount = 12;
    for (uint32_t i = 0; i < kPillarCount; ++i) {
        const float angle = static_cast<float>(i) / static_cast<float>(kPillarCount) * glm::two_pi<float>();
        const float radius = 28.0F;
        const glm::vec3 position(std::cos(angle) * radius, 3.0F + kGroundClearance, std::sin(angle) * radius);
        const glm::vec3 scale(1.5F, 6.0F, 1.5F);
        grouped[cubeMesh].push_back(
                makeInstance(meshData[cubeMesh], cubeMesh, 1, makeTransform(position, -angle, scale)));
    }
    // Pedestals in the center area.
    for (const PedestalSpec& pedestal : kPedestals) {
        const glm::vec3 position(pedestal.x, pedestalCenterY, pedestal.z);
        grouped[cubeMesh].push_back(makeInstance(meshData[cubeMesh], cubeMesh, 1,
                makeTransform(position, 0.0F, { kPedestalScaleXZ, kPedestalScaleY, kPedestalScaleXZ })));
    }

    // Spheres: ring on the ground and a few floating ones.
    constexpr uint32_t kRingSpheres = 16;
    for (uint32_t i = 0; i < kRingSpheres; ++i) {
        const float angle = static_cast<float>(i) / static_cast<float>(kRingSpheres) * glm::two_pi<float>();
        const float radius = 12.0F;
        const glm::vec3 position(std::cos(angle) * radius, 1.2F, std::sin(angle) * radius);
        const uint32_t material = (i % 2 == 0) ? 2 : 3;
        grouped[sphereMesh].push_back(makeInstance(
                meshData[sphereMesh], sphereMesh, material, makeTransform(position, 0.0F, glm::vec3(1.1F))));
    }
    for (uint32_t i = 0; i < 8; ++i) {
        const float angle = static_cast<float>(i) / 8.0F * glm::two_pi<float>() + 0.3F;
        const glm::vec3 position(std::cos(angle) * 6.5F, 4.0F + hash01(i, 5) * 2.0F, std::sin(angle) * 6.5F);
        const uint32_t material = (i % 2 == 0) ? 3 : 2;
        const float scale = 0.65F + hash01(i, 9) * 0.25F;
        grouped[sphereMesh].push_back(makeInstance(
                meshData[sphereMesh], sphereMesh, material, makeTransform(position, 0.0F, glm::vec3(scale))));
    }

    // Robot heads scattered in a deterministic grid across the platform. The wide preset
    // spreads a larger default field across a 220-unit area, most of it outside the +/-32
    // shadow-covered arena, to exercise shadow-caster culling. One head per pedestal is
    // placed on top of the cube, so the grid skips cells that would intersect a pedestal.
    const uint32_t robotCount =
            options.instancesOverride >= 0 ? static_cast<uint32_t>(options.instancesOverride) : (wide ? 4096u : 512u);
    const float gridExtent = wide ? 220.0F : 46.0F;
    const uint32_t pedestalHeads = std::min(robotCount, kPedestalCount);
    const uint32_t gridRobotCount = robotCount - pedestalHeads;
    if (gridRobotCount > 0) {
        const uint32_t columns = static_cast<uint32_t>(std::ceil(std::sqrt(static_cast<double>(robotCount))));
        const float spacing = gridExtent / static_cast<float>(std::max(columns, 2U) - 1U);
        const float robotRadius = meshData[robotMesh].bounds.radius();
        const auto overlapsPedestal = [&](float x, float z, float scale) {
            const float padding = robotRadius * scale + 0.02F;
            for (const PedestalSpec& pedestal : kPedestals) {
                if (std::abs(x - pedestal.x) < kPedestalHalfExtent + padding &&
                        std::abs(z - pedestal.z) < kPedestalHalfExtent + padding) {
                    return true;
                }
            }
            return false;
        };
        const uint32_t gridCells = columns * columns;
        uint32_t placed = 0;
        for (uint32_t candidate = 0; placed < gridRobotCount; ++candidate) {
            uint32_t gx = candidate % columns;
            int32_t gz = static_cast<int32_t>(candidate / columns);
            if (candidate >= gridCells) {
                // Fill any replacement cells on the far side of the grid instead of extending
                // toward the camera, keeping visibility/overdraw stable for dense scenes.
                const uint32_t extra = candidate - gridCells;
                gx = extra % columns;
                gz = -1 - static_cast<int32_t>(extra / columns);
            }
            const float x = (static_cast<float>(gx) - (static_cast<float>(columns) - 1.0F) * 0.5F) * spacing;
            const float z = (static_cast<float>(gz) - (static_cast<float>(columns) - 1.0F) * 0.5F) * spacing;
            const float yaw = hash01(candidate, 7) * glm::two_pi<float>();
            const float scale = 0.34F + hash01(candidate, 11) * 0.14F;
            if (overlapsPedestal(x, z, scale)) {
                continue;
            }
            const float y = 0.42F + hash01(candidate, 3) * 0.18F;
            const glm::mat4 transform =
                    makeTransform({ x, y, z }, yaw, glm::vec3(scale)); // robot head model height ~2 units
            grouped[robotMesh].push_back(makeInstance(meshData[robotMesh], robotMesh, 4, transform));
            ++placed;
        }
    }
    const float robotModelMinY = meshData[robotMesh].bounds.min.y;
    for (uint32_t i = 0; i < pedestalHeads; ++i) {
        const float yaw = hash01(i, 7) * glm::two_pi<float>();
        const float scale = 0.42F + hash01(i, 11) * 0.06F;
        const float y = pedestalTopY - robotModelMinY * scale;
        const glm::mat4 transform = makeTransform({ kPedestals[i].x, y, kPedestals[i].z }, yaw, glm::vec3(scale));
        grouped[robotMesh].push_back(makeInstance(meshData[robotMesh], robotMesh, 4, transform));
    }

    // Concatenate instances grouped by mesh so each mesh owns a contiguous instance range.
    uint32_t runningInstance = 0;
    for (size_t meshIndex = 0; meshIndex < grouped.size(); ++meshIndex) {
        scene.meshes[meshIndex].firstInstance = runningInstance;
        scene.meshes[meshIndex].instanceCount = static_cast<uint32_t>(grouped[meshIndex].size());
        for (const InstanceData& instance : grouped[meshIndex]) {
            scene.instances.push_back(instance);
        }
        runningInstance += static_cast<uint32_t>(grouped[meshIndex].size());
    }

    // Point lights in colored rings.
    const glm::vec3 palette[] = {
        { 1.0F, 0.45F, 0.20F },
        { 0.25F, 0.75F, 1.0F },
        { 1.0F, 0.30F, 0.70F },
        { 0.35F, 1.0F, 0.55F },
        { 0.80F, 0.45F, 1.0F },
        { 1.0F, 0.85F, 0.35F },
    };
    constexpr uint32_t kPointLights = 32;
    for (uint32_t i = 0; i < kPointLights; ++i) {
        const float angle = static_cast<float>(i) / static_cast<float>(kPointLights) * glm::two_pi<float>();
        const float radius = 7.5F + static_cast<float>(i % 4) * 2.6F;
        const float height = 2.2F + static_cast<float>(i % 5) * 0.85F;
        PointLight light;
        light.positionRadius = { std::cos(angle) * radius, height, std::sin(angle) * radius, 9.0F };
        const glm::vec3 color = palette[i % 6];
        light.colorIntensity = { color.x, color.y, color.z, 26.0F + static_cast<float>(i % 3) * 6.0F };
        scene.lights.push_back(light);
    }

    scene.camera.position = { 0.0F, 16.0F, 30.0F };
    scene.camera.target = { 0.0F, 1.0F, 0.0F };
    scene.camera.fovY = glm::radians(50.0F);
    scene.camera.nearPlane = 0.1F;
    scene.camera.farPlane = wide ? 400.0F : 220.0F;

    scene.bounds = wide ? Aabb::fromMinMax({ -128.0F, 0.0F, -128.0F }, { 128.0F, 6.5F, 128.0F })
                        : Aabb::fromMinMax({ -32.0F, 0.0F, -32.0F }, { 32.0F, 6.5F, 32.0F });
    scene.shadowBounds = Aabb::fromMinMax({ -32.0F, 0.0F, -32.0F }, { 32.0F, 6.5F, 32.0F });
    return scene;
}

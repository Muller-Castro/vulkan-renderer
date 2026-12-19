#pragma once

#include "scene/mesh.hpp"

#include <filesystem>

// Loads static triangle geometry (positions, normals, UVs, indices) from a .glb/.gltf file,
// flattening scene node transforms into a single mesh in local space. Skinning, animation and
// embedded materials are not applied here; the demo scene assigns its own PBR material.
MeshData loadGltfMesh(const std::filesystem::path& path);

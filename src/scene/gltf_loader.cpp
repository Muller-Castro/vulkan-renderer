#include "scene/gltf_loader.hpp"

#include "util/log.hpp"

#include <cgltf.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <cstring>
#include <vector>

namespace {

void appendNode(cgltf_node* node, const glm::mat4& parentTransform, MeshData& mesh, bool& ok) {
    if (node == nullptr) {
        return;
    }
    float localData[16];
    cgltf_node_transform_local(node, localData);
    const glm::mat4 local = glm::make_mat4(localData);
    const glm::mat4 world = parentTransform * local;

    if (node->mesh != nullptr) {
        const glm::mat4 normalMatrix = glm::transpose(glm::inverse(world));
        for (cgltf_size primitiveIndex = 0; primitiveIndex < node->mesh->primitives_count; ++primitiveIndex) {
            const cgltf_primitive& primitive = node->mesh->primitives[primitiveIndex];
            if (primitive.type != cgltf_primitive_type_triangles) {
                continue;
            }
            const cgltf_accessor* positionAccessor = nullptr;
            const cgltf_accessor* normalAccessor = nullptr;
            const cgltf_accessor* uvAccessor = nullptr;
            for (cgltf_size attributeIndex = 0; attributeIndex < primitive.attributes_count; ++attributeIndex) {
                const cgltf_attribute& attribute = primitive.attributes[attributeIndex];
                if (attribute.type == cgltf_attribute_type_position) {
                    positionAccessor = attribute.data;
                } else if (attribute.type == cgltf_attribute_type_normal) {
                    normalAccessor = attribute.data;
                } else if (attribute.type == cgltf_attribute_type_texcoord && attribute.index == 0) {
                    uvAccessor = attribute.data;
                }
            }
            if (positionAccessor == nullptr) {
                continue;
            }

            const uint32_t baseVertex = static_cast<uint32_t>(mesh.vertices.size());
            const cgltf_size vertexCount = positionAccessor->count;
            for (cgltf_size vertexIndex = 0; vertexIndex < vertexCount; ++vertexIndex) {
                float position[3] = { 0.0F, 0.0F, 0.0F };
                float normal[3] = { 0.0F, 1.0F, 0.0F };
                float uv[2] = { 0.0F, 0.0F };
                cgltf_accessor_read_float(positionAccessor, vertexIndex, position, 3);
                if (normalAccessor != nullptr) {
                    cgltf_accessor_read_float(normalAccessor, vertexIndex, normal, 3);
                }
                if (uvAccessor != nullptr) {
                    cgltf_accessor_read_float(uvAccessor, vertexIndex, uv, 2);
                }
                Vertex vertex;
                vertex.position = glm::vec3(world * glm::vec4(position[0], position[1], position[2], 1.0F));
                vertex.normal =
                        glm::normalize(glm::vec3(normalMatrix * glm::vec4(normal[0], normal[1], normal[2], 0.0F)));
                vertex.uv = { uv[0], uv[1] };
                mesh.vertices.push_back(vertex);
            }

            if (primitive.indices != nullptr) {
                const cgltf_size indexCount = primitive.indices->count;
                for (cgltf_size index = 0; index < indexCount; ++index) {
                    const cgltf_size value = cgltf_accessor_read_index(primitive.indices, index);
                    mesh.indices.push_back(baseVertex + static_cast<uint32_t>(value));
                }
            } else {
                for (cgltf_size vertexIndex = 0; vertexIndex < vertexCount; ++vertexIndex) {
                    mesh.indices.push_back(baseVertex + static_cast<uint32_t>(vertexIndex));
                }
            }
        }
    }

    for (cgltf_size childIndex = 0; childIndex < node->children_count; ++childIndex) {
        appendNode(node->children[childIndex], world, mesh, ok);
    }
    ok = true;
}

} // namespace

MeshData loadGltfMesh(const std::filesystem::path& path) {
    cgltf_options options{};
    cgltf_data* data = nullptr;
    cgltf_result result = cgltf_parse_file(&options, path.string().c_str(), &data);
    if (result != cgltf_result_success) {
        util::fatal("Failed to parse glTF '{}' (error {})", path.string(), static_cast<int>(result));
    }
    result = cgltf_load_buffers(&options, data, path.string().c_str());
    if (result != cgltf_result_success) {
        cgltf_free(data);
        util::fatal("Failed to load glTF buffers for '{}' (error {})", path.string(), static_cast<int>(result));
    }

    MeshData mesh;
    bool ok = false;
    if (data->scene != nullptr) {
        for (cgltf_size nodeIndex = 0; nodeIndex < data->scene->nodes_count; ++nodeIndex) {
            appendNode(data->scene->nodes[nodeIndex], glm::mat4(1.0F), mesh, ok);
        }
    } else {
        for (cgltf_size nodeIndex = 0; nodeIndex < data->nodes_count; ++nodeIndex) {
            appendNode(&data->nodes[nodeIndex], glm::mat4(1.0F), mesh, ok);
        }
    }
    cgltf_free(data);

    if (mesh.vertices.empty() || mesh.indices.empty()) {
        util::fatal("glTF '{}' contains no triangle geometry", path.string());
    }
    mesh.updateBounds();
    return mesh;
}

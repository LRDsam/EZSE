#include "EZSE/Engine/Resources/Gltf.h"

#include "EZSE/Core/Log.h"

#include "cgltf.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

namespace ezse {

namespace {

// Frees the data of cgltf when the unique_ptr that holds it goes away.
struct DataCloser {
    void operator()(cgltf_data* data) const {
        cgltf_free(data);
    }
};

// How far two floats from a file may differ and still count as the same: Blender writes values
// like 0.99999994 for 1.
constexpr float c_tolerance = 0.0001f;

// Whether scale is the same on all three axes.
bool IsUniform(const Vec3& scale) {
    return std::abs(scale.x - scale.y) <= c_tolerance && std::abs(scale.x - scale.z) <= c_tolerance;
}

// Whether rotation (of length 1) does not turn. Dot with the default rotation is w, the cosine of
// half the angle: 1 for no turn, and -1 for -q, which is the same orientation.
bool IsNoTurn(const Quat& rotation) {
    return std::abs(Dot(rotation, Quat{})) >= 1.0f - c_tolerance;
}

// Adds node, and then all its children, to scene.nodes, each with its transform in the world.
// parentWorld is the transform of the parent in the world; for a node without a parent it is the
// default Transform. Returns false, after logging why, if a node cannot be placed.
bool AddNode(const cgltf_data& data, const cgltf_node& node, const Transform& parentWorld,
             SceneData& scene) {
    const char* name = node.name != nullptr ? node.name : "";
    // A matrix may hold a shear or a mirror that a Transform cannot take apart into position,
    // rotation and scale; Blender always writes translation, rotation and scale.
    if (node.has_matrix) {
        LogError("glTF node '{}' has a matrix; only translation, rotation and scale work", name);
        return false;
    }
    // cgltf fills in what the file leaves out with the default: no move, no turn, scale 1.
    const Transform localTransform = {
        .position = {node.translation[0], node.translation[1], node.translation[2]},
        .rotation = {node.rotation[0], node.rotation[1], node.rotation[2], node.rotation[3]},
        .scale = {node.scale[0], node.scale[1], node.scale[2]},
    };
    // A Transform scales, then turns. Stacking two of them only stays a Transform if the parent's
    // scale can be moved past the child's rotation: when that scale is the same on every axis, or
    // when the child does not turn. Otherwise the node is sheared in the file, and the result here
    // is an approximation without the shear.
    if (!IsUniform(parentWorld.scale) && !IsNoTurn(localTransform.rotation)) {
        LogWarn("glTF node '{}' is turned under a parent that is scaled unevenly; it is placed "
                "without the shear that gives",
                name);
    }

    // The parent applied to the child: the scales multiplied per axis, the child's turn followed
    // by the parent's, and the child's position, which is in the parent's space, scaled and turned
    // like the parent and moved to where the parent stands.
    Transform world;
    world.scale = Scale(parentWorld.scale, localTransform.scale);
    world.rotation = parentWorld.rotation * localTransform.rotation;
    world.position =
        parentWorld.position +
        Rotate(parentWorld.rotation, Scale(parentWorld.scale, localTransform.position));

    // Empty nodes, cameras and lights only place their children; only a node with a mesh is kept.
    // Its name is that of the node (the object in Blender), not that of its mesh.
    if (node.mesh != nullptr) {
        scene.nodes.push_back(SceneNode{
            .name = name,
            .mesh = cgltf_mesh_index(&data, node.mesh),
            .transform = world,
        });
    }

    for (cgltf_size child = 0; child < node.children_count; ++child) {
        if (!AddNode(data, *node.children[child], world, scene)) {
            return false;
        }
    }
    return true;
}

} // namespace

std::optional<SceneData> ParseGltf(std::span<const std::uint8_t> fileBytes) {
    const cgltf_options options{};
    cgltf_data* dataPtr = nullptr;

    cgltf_result result = cgltf_parse(&options, fileBytes.data(), fileBytes.size(), &dataPtr);
    if (result != cgltf_result_success) {
        LogError("Failed to parse glTF (cgltf_result {})", static_cast<int>(result));
        return std::nullopt;
    }

    const std::unique_ptr<cgltf_data, DataCloser> data(dataPtr);
    result = cgltf_validate(data.get());
    if (result != cgltf_result_success) {
        LogError("The glTF file is not valid (cgltf_result {})", static_cast<int>(result));
        return std::nullopt;
    }

    // Only buffers inside the file: the binary chunk of a .glb (no uri) or a data: uri. Without a
    // path, cgltf would look for any other file relative to the working directory.
    for (cgltf_size i = 0; i < data->buffers_count; ++i) {
        const char* uri = data->buffers[i].uri;
        if (uri != nullptr && !std::string_view(uri).starts_with("data:")) {
            LogError("The glTF buffer '{}' is in another file; only .glb or data: uris work", uri);
            return std::nullopt;
        }
    }

    result = cgltf_load_buffers(&options, data.get(), nullptr);
    if (result != cgltf_result_success) {
        LogError("Failed to load the buffers of the glTF file (cgltf_result {})",
                 static_cast<int>(result));
        return std::nullopt;
    }

    SceneData scene;

    // Materials first, in the same order as in the file, so that the index of a material in
    // scene.materials is the index that cgltf_material_index gives for a primitive.
    scene.materials.resize(data->materials_count);
    for (cgltf_size i = 0; i < data->materials_count; ++i) {
        const cgltf_material* gltfMat = &data->materials[i];
        SceneMaterial& material = scene.materials[i];
        if (gltfMat->name != nullptr) {
            material.name = gltfMat->name;
        }
        // Without the metallic-roughness model the material keeps the default white.
        if (gltfMat->has_pbr_metallic_roughness) {
            // baseColorFactor is RGBA; the alpha is dropped.
            const cgltf_float* color = gltfMat->pbr_metallic_roughness.base_color_factor;
            material.baseColor = Vec3{color[0], color[1], color[2]};
        }
    }

    scene.meshes.resize(data->meshes_count);
    for (cgltf_size i = 0; i < data->meshes_count; ++i) {
        const cgltf_mesh* gltfMesh = &data->meshes[i];
        SceneMesh& mesh = scene.meshes[i];
        if (gltfMesh->name != nullptr) {
            mesh.name = gltfMesh->name;
        }

        for (cgltf_size j = 0; j < gltfMesh->primitives_count; ++j) {
            const cgltf_primitive* cgltfPrim = &gltfMesh->primitives[j];
            // Points, lines, strips and fans are skipped rather than failing the whole file: the
            // rest of the mesh can still be drawn.
            if (cgltfPrim->type != cgltf_primitive_type_triangles) {
                LogWarn("Skipping a primitive of glTF mesh {} that is not a list of triangles "
                        "(cgltf_primitive_type {})",
                        i, static_cast<int>(cgltfPrim->type));
                continue;
            }

            // The last argument is the set index: the 0 of TEXCOORD_0.
            const cgltf_accessor* posAccessor =
                cgltf_find_accessor(cgltfPrim, cgltf_attribute_type_position, 0);
            const cgltf_accessor* normalAccessor =
                cgltf_find_accessor(cgltfPrim, cgltf_attribute_type_normal, 0);
            const cgltf_accessor* texAccessor =
                cgltf_find_accessor(cgltfPrim, cgltf_attribute_type_texcoord, 0);
            if (posAccessor == nullptr || normalAccessor == nullptr) {
                LogError("A primitive of glTF mesh {} has no POSITION or NORMAL", i);
                return std::nullopt;
            }
            // read_float leaves the rest of a Vertex field untouched when an element has fewer
            // components, so a VEC2 position would not fail on its own.
            if (posAccessor->type != cgltf_type_vec3 || normalAccessor->type != cgltf_type_vec3) {
                LogError("POSITION and NORMAL of glTF mesh {} must be VEC3", i);
                return std::nullopt;
            }

            SceneSubmesh submesh;
            // resize value-initializes each Vertex, so a missing TEXCOORD_0 leaves uv at (0, 0).
            submesh.mesh.vertices.resize(posAccessor->count);
            for (cgltf_size v = 0; v < posAccessor->count; ++v) {
                Vertex& vertex = submesh.mesh.vertices[v];
                bool read = cgltf_accessor_read_float(posAccessor, v, vertex.position, 3) &&
                            cgltf_accessor_read_float(normalAccessor, v, vertex.normal, 3);
                if (texAccessor != nullptr) {
                    read = read && cgltf_accessor_read_float(texAccessor, v, vertex.uv, 2);
                    // glTF puts (0, 0) at the top left of a texture, Vertex at the bottom left.
                    vertex.uv[1] = 1.0f - vertex.uv[1];
                }
                if (!read) {
                    // Sparse accessors, and texture coordinates with more than two components.
                    LogError("Failed to read vertex {} of glTF mesh {}", v, i);
                    return std::nullopt;
                }
            }

            // cgltf_validate has already checked that no index points past the last vertex.
            if (cgltfPrim->indices != nullptr) {
                submesh.mesh.indices.resize(cgltfPrim->indices->count);
                for (cgltf_size index = 0; index < cgltfPrim->indices->count; ++index) {
                    // glTF stores indices in at most 32 bits, so the cast loses nothing.
                    const cgltf_size value = cgltf_accessor_read_index(cgltfPrim->indices, index);
                    submesh.mesh.indices[index] = static_cast<std::uint32_t>(value);
                }
            } else {
                // Without indices the vertices are already in triangle order: 0, 1, 2 is the
                // first triangle, 3, 4, 5 the second, and so on.
                submesh.mesh.indices.resize(submesh.mesh.vertices.size());
                for (std::size_t index = 0; index < submesh.mesh.vertices.size(); ++index) {
                    submesh.mesh.indices[index] = static_cast<std::uint32_t>(index);
                }
            }

            // Without a material, submesh.material stays -1: the default material.
            if (cgltfPrim->material != nullptr) {
                submesh.material =
                    static_cast<int>(cgltf_material_index(data.get(), cgltfPrim->material));
            }

            mesh.submeshes.push_back(std::move(submesh));
        }
    }

    // The tree starts at the root nodes of the default scene. A file without "scene" names none;
    // then every node without a parent is a root.
    if (data->scene != nullptr) {
        for (cgltf_size i = 0; i < data->scene->nodes_count; ++i) {
            if (!AddNode(*data, *data->scene->nodes[i], Transform{}, scene)) {
                return std::nullopt;
            }
        }
    } else {
        for (cgltf_size i = 0; i < data->nodes_count; ++i) {
            const cgltf_node& node = data->nodes[i];
            if (node.parent == nullptr && !AddNode(*data, node, Transform{}, scene)) {
                return std::nullopt;
            }
        }
    }

    return scene;
}

std::optional<SceneData> LoadSceneData(const VirtualFileSystem& fileSystem, std::string_view path) {
    std::optional<std::vector<std::uint8_t>> bytes = fileSystem.ReadBinary(path);
    if (!bytes) {
        return std::nullopt;
    }
    std::optional<SceneData> sceneData = ParseGltf(*bytes);
    if (!sceneData) {
        LogError("Failed to load SceneData: '{}'", path);
        return std::nullopt;
    }
    return sceneData;
}

} // namespace ezse

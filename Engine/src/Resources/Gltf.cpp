#include "EZSE/Engine/Resources/Gltf.h"

#include "EZSE/Core/Log.h"

#include "cgltf.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
#include <utility>

namespace ezse {

namespace {

// Frees the data of cgltf when the unique_ptr that holds it goes away.
struct DataCloser {
    void operator()(cgltf_data* data) const { cgltf_free(data); }
};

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
                    "(cgltf_primitive_type {})", i, static_cast<int>(cgltfPrim->type));
                continue;
            }

            // The last argument is the set index: the 0 of TEXCOORD_0.
            const cgltf_accessor* posAccessor = cgltf_find_accessor(cgltfPrim,
                cgltf_attribute_type_position, 0);
            const cgltf_accessor* normalAccessor = cgltf_find_accessor(cgltfPrim,
                cgltf_attribute_type_normal, 0);
            const cgltf_accessor* texAccessor = cgltf_find_accessor(cgltfPrim,
                cgltf_attribute_type_texcoord, 0);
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

            ScenePrimitive prim;
            // resize value-initializes each Vertex, so a missing TEXCOORD_0 leaves uv at (0, 0).
            prim.mesh.vertices.resize(posAccessor->count);
            for (cgltf_size v = 0; v < posAccessor->count; ++v) {
                Vertex& vertex = prim.mesh.vertices[v];
                bool read = cgltf_accessor_read_float(posAccessor, v, vertex.position, 3)
                    && cgltf_accessor_read_float(normalAccessor, v, vertex.normal, 3);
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
                prim.mesh.indices.resize(cgltfPrim->indices->count);
                for (cgltf_size index = 0; index < cgltfPrim->indices->count; ++index) {
                    // glTF stores indices in at most 32 bits, so the cast loses nothing.
                    const cgltf_size value = cgltf_accessor_read_index(cgltfPrim->indices, index);
                    prim.mesh.indices[index] = static_cast<std::uint32_t>(value);
                }
            } else {
                // Without indices the vertices are already in triangle order: 0, 1, 2 is the
                // first triangle, 3, 4, 5 the second, and so on.
                prim.mesh.indices.resize(prim.mesh.vertices.size());
                for (std::size_t index = 0; index < prim.mesh.vertices.size(); ++index) {
                    prim.mesh.indices[index] = static_cast<std::uint32_t>(index);
                }
            }

            // Without a material, prim.material stays -1: the default material.
            if (cgltfPrim->material != nullptr) {
                prim.material =
                    static_cast<int>(cgltf_material_index(data.get(), cgltfPrim->material));
            }

            mesh.primitives.push_back(std::move(prim));
        }
    }

    return scene;
}

} // namespace ezse

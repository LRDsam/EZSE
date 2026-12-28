#include "EZSE/Engine/Level.h"

#include "EZSE/Engine/Components/Collider.h"
#include "EZSE/Engine/Components/MeshRenderer.h"
#include "EZSE/Engine/Components/Transform.h"
#include "EZSE/Engine/Engine.h"
#include "EZSE/Engine/Resources/GPUResourceManager.h"
#include "EZSE/Engine/Resources/Gltf.h"
#include "EZSE/Engine/Resources/SceneData.h"

#include "EZSE/Physics/Shapes.h"

#include "EZSE/Renderer/Material.h"

#include "EZSE/ECS/Entity.h"
#include "EZSE/ECS/World.h"

#include "EZSE/Math/Aabb.h"
#include "EZSE/Math/Quat.h"
#include "EZSE/Math/Vec3.h"

#include "EZSE/Core/Log.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>

namespace ezse {

namespace {

// A node whose name starts with this is a box collider, not drawn. UBX_<name> belongs to the
// node <name>.
constexpr std::string_view c_colliderPrefix = "UBX_";

// Whether name starts with one of prefixes.
bool StartsWithAny(std::string_view name, std::span<const std::string_view> prefixes) {
    return std::any_of(prefixes.begin(), prefixes.end(),
                       [name](std::string_view prefix) { return name.starts_with(prefix); });
}

// The smallest box along the axes around the vertices of mesh, in the space of the mesh. mesh
// has at least one vertex.
Aabb ComputeBounds(const MeshData& mesh) {
    Vec3 min{mesh.vertices[0].position[0],
             mesh.vertices[0].position[1],
             mesh.vertices[0].position[2]};
    Vec3 max = min;
    for (std::size_t i = 1; i < mesh.vertices.size(); ++i) {
        const float* position = mesh.vertices[i].position;
        min.x = std::min(min.x, position[0]);
        min.y = std::min(min.y, position[1]);
        min.z = std::min(min.z, position[2]);
        max.x = std::max(max.x, position[0]);
        max.y = std::max(max.y, position[1]);
        max.z = std::max(max.z, position[2]);
    }
    return Aabb{min, max};
}

// The box around all submeshes of mesh, in the space of the mesh. Empty without any vertices.
std::optional<Aabb> ComputeBounds(const SceneMesh& mesh) {
    std::optional<Aabb> bounds;
    for (const SceneSubmesh& submesh : mesh.submeshes) {
        if (submesh.mesh.vertices.empty()) {
            continue;
        }
        const Aabb submeshBounds = ComputeBounds(submesh.mesh);
        bounds = bounds ? Merge(*bounds, submeshBounds) : submeshBounds;
    }
    return bounds;
}

// How far two values read from a file may differ and still count as the same.
constexpr float c_tolerance = 1e-4f;

// True if scale is the same on each axis.
bool IsUniform(const Vec3& scale) {
    return std::abs(scale.x - scale.y) <= c_tolerance && std::abs(scale.x - scale.z) <= c_tolerance;
}

// True if rotation does not turn. w is the cosine of half the angle, and q and -q are the same
// orientation, so only |w| close to 1 counts.
bool IsUnrotated(const Quat& rotation) {
    return std::abs(rotation.w) >= 1.0f - c_tolerance;
}

// The box relative to an entity with the Transform object, from the same box in the world: the
// reverse of WorldShape. Move back, turn back, then divide by the scale; the rotation of the box
// becomes relative to that of object. WorldShape scales a box along its own axes, so this is only
// exact if the scale of object is the same on each axis or the result has no rotation of its own.
// No part of the scale of object may be 0.
Box ToObjectSpace(const Box& worldBox, const Transform& object) {
    const Vec3 inverseScale{1.0f / object.scale.x,
                                  1.0f / object.scale.y,
                                  1.0f / object.scale.z};
    const Quat inverseRotation = Conjugate(object.rotation);
    return Box{
        // The scale keeps its sign here, as in WorldShape: a mirrored object mirrors the center.
        .center = Scale(inverseScale,
                              Rotate(inverseRotation, worldBox.center - object.position)),
        // A size cannot be negative, but the scale of a mirrored object can.
        .halfExtents = Scale(worldBox.halfExtents,
                                   Vec3{std::abs(inverseScale.x),
                                              std::abs(inverseScale.y),
                                              std::abs(inverseScale.z)}),
        // WorldShape turns by the box first, then by the entity: object.rotation * rotation.
        .rotation = inverseRotation * worldBox.rotation};
}

} // namespace

std::optional<Level> LoadLevel(Engine& engine, std::string_view path,
                               std::span<const std::string_view> markerPrefixes) {
    const std::optional<SceneData> sceneData = LoadSceneData(engine.GetFileSystem(), path);
    if (!sceneData) {
        return std::nullopt;
    }
    World& world = engine.GetWorld();
    // Headless there is nothing to draw with: the entities then get no MeshRenderer.
    GPUResourceManager* resources = engine.IsHeadless() ? nullptr : &engine.GetGPUResources();
    ShaderHandle shader;
    if (resources != nullptr) {
        shader = resources->LoadShader("engine/shaders/lit.vert", "engine/shaders/lit.frag");
    }

    // The entity of the first submesh of each visible node, by the name of the node: where the
    // collider of a UBX_ node with the same name goes.
    std::unordered_map<std::string, Entity> entitiesByName;

    // A mesh is loaded once per entity that uses it, under the key path#mesh/submesh: nodes that
    // share a mesh share its GPU mesh, and its count matches the number of entities using it.
    std::uint32_t count = 0;
    for (std::size_t i = 0; i < sceneData->nodes.size(); ++i) {
        const SceneNode& node = sceneData->nodes[i];
        if (node.name.starts_with(c_colliderPrefix) || StartsWithAny(node.name, markerPrefixes)) {
            continue;
        }

        const SceneMesh& mesh = sceneData->meshes[node.mesh];
        for (std::size_t j = 0; j < mesh.submeshes.size(); ++j) {
            const Entity entity = world.CreateEntity();
            world.AddComponent(entity, node.transform);
            if (resources != nullptr) {
                const SceneSubmesh& submesh = mesh.submeshes[j];
                const std::string key = std::format("{}#{}/{}", path, node.mesh, j);
                const MeshHandle handle = resources->LoadMesh(key, submesh.mesh);

                // Without a material the submesh is white, like the default material of glTF.
                Vec3 tint = {1.0f, 1.0f, 1.0f};
                if (submesh.material != -1) {
                    tint = sceneData->materials[submesh.material].baseColor;
                }
                world.AddComponent(entity,
                                   MeshRenderer{.mesh = handle,
                                                .material = {.shader = shader, .tint = tint}});
            }

            if (j == 0) {
                entitiesByName.emplace(node.name, entity);
            }
            ++count;
        }
    }

    // The UBX_ nodes, after all visible nodes: the node a collider belongs to can come later in
    // the file.
    for (const SceneNode& node : sceneData->nodes) {
        if (!node.name.starts_with(c_colliderPrefix) || StartsWithAny(node.name, markerPrefixes)) {
            continue;
        }

        const std::optional<Aabb> bounds = ComputeBounds(sceneData->meshes[node.mesh]);
        if (!bounds) {
            LogWarn("Collider node '{}' in '{}' has no vertices; it is skipped", node.name,
                    path);
            continue;
        }
        const Box localBox{.center = (bounds->min + bounds->max) * 0.5f,
                           .halfExtents = (bounds->max - bounds->min) * 0.5f};

        const std::string objectName = node.name.substr(c_colliderPrefix.size());
        const auto it = entitiesByName.find(objectName);
        if (it != entitiesByName.end()) {
            // On the entity of the object: the box in the world, moved into the space of the
            // object, so a ray that hits it hits the object and the box moves along with it.
            const Entity entity = it->second;
            if (world.HasComponent<Collider>(entity)) {
                LogWarn("Collider node '{}' in '{}' is the second one of its object; it is skipped",
                        node.name, path);
                continue;
            }
            const Box worldBox =
                std::get<Box>(WorldShape(Collider{.shape = localBox}, node.transform));
            const Transform& objectTransform = world.GetComponent<Transform>(entity);
            const Box objectBox = ToObjectSpace(worldBox, objectTransform);
            if (!IsUniform(objectTransform.scale) && !IsUnrotated(objectBox.rotation)) {
                LogWarn("Collider node '{}' in '{}' is turned on an object that is scaled "
                        "unevenly; its box will not fit exactly",
                        node.name, path);
            }
            world.AddComponent(entity, Collider{.shape = objectBox});
        } else {
            // On an entity of its own, placed like the node, so the box needs no moving.
            LogInfo("Collider node '{}' in '{}' has no object named '{}'; it gets an entity "
                    "of its own",
                    node.name, path, objectName);
            const Entity entity = world.CreateEntity();
            world.AddComponent(entity, node.transform);
            world.AddComponent(entity, Collider{.shape = localBox});
            ++count;
        }
    }

    Level level;
    for (const SceneNode& node : sceneData->nodes) {
        if (!StartsWithAny(node.name, markerPrefixes)) {
            continue;
        }

        const std::optional<Aabb> bounds = ComputeBounds(sceneData->meshes[node.mesh]);
        if (!bounds) {
            LogWarn("Marker node '{}' in '{}' has no vertices; it is skipped", node.name, path);
            continue;
        }
        const Vec3 localBottom{(bounds->min.x + bounds->max.x) * 0.5f, bounds->min.y,
                               (bounds->min.z + bounds->max.z) * 0.5f};
        // The same point in the world: scaled, then turned, then moved, like the node itself.
        const Transform& transform = node.transform;
        const Vec3 worldBottom =
            transform.position + Rotate(transform.rotation, Scale(transform.scale, localBottom));
        level.markers.push_back(LevelMarker{
            .name = node.name,
            .transform = {.position = worldBottom, .rotation = transform.rotation}});
    }

    LogInfo("Loaded {} nodes from '{}': {} entities and {} markers", sceneData->nodes.size(), path,
            count, level.markers.size());
    return level;
}

} // namespace ezse

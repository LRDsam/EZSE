#pragma once

#include "EZSE/Engine/Components/Transform.h"
#include "EZSE/Engine/Resources/MeshData.h"
#include "EZSE/Math/Vec3.h"

#include <cstddef>
#include <string>
#include <vector>

namespace ezse {

// The color of a material: baseColorFactor of glTF, linear, without alpha.
struct SceneMaterial {
    std::string name;
    Vec3 baseColor = {1.0f, 1.0f, 1.0f};
};

// A part of a mesh with one material (a primitive in glTF). material is an index into SceneData::materials,
// or -1 for the default material.
struct SceneSubmesh {
    MeshData mesh;
    int material = -1;
};

struct SceneMesh {
    std::string name;
    std::vector<SceneSubmesh> submeshes;
};

// A node of the file that has a mesh, placed in the world:
// its own transform stacked on those of all its parents.
struct SceneNode {
    std::string name;
    std::size_t mesh = 0;  // index into SceneData::meshes
    Transform transform;   // in the world
};

struct SceneData {
    std::vector<SceneMesh> meshes;
    std::vector<SceneMaterial> materials;
    std::vector<SceneNode> nodes;
};

} // namespace ezse

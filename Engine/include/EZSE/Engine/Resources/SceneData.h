#pragma once

#include "EZSE/Engine/Resources/MeshData.h"
#include "EZSE/Math/Vec3.h"

#include <string>
#include <vector>

namespace ezse {

// The color of a material: baseColorFactor of glTF, linear, without alpha.
struct SceneMaterial {
    std::string name;
    Vec3 baseColor = {1.0f, 1.0f, 1.0f};
};

// A part of a mesh with one material. material is an index into SceneData::materials,
// or -1 for the default material.
struct ScenePrimitive {
    MeshData mesh;
    int material = -1;
};

struct SceneMesh {
    std::string name;
    std::vector<ScenePrimitive> primitives;
};

struct SceneData {
    std::vector<SceneMesh> meshes;
    std::vector<SceneMaterial> materials;
};

} // namespace ezse

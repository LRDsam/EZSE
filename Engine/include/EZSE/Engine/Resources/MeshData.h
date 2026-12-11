#pragma once

#include "EZSE/Renderer/Mesh.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace ezse {

// A mesh in memory, before it goes to the GPU: what a file parser makes and
// Renderer::CreateMesh takes.
struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
};

// True if Renderer::CreateMesh accepts data; otherwise logs why, with name, and returns false.
bool ValidateMeshData(const MeshData& data, std::string_view name);

} // namespace ezse

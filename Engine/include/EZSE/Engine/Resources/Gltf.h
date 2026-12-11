#pragma once

#include "EZSE/Engine/Resources/SceneData.h"

#include "EZSE/Core/VirtualFileSystem.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace ezse {

// Reads a glTF 2.0 file that is already in memory, .glb or .gltf, with all buffers inside the file.
// Returns nothing (and logs why) if the bytes are not such a file.
std::optional<SceneData> ParseGltf(std::span<const std::uint8_t> fileBytes);

// Reads the glTF file at a virtual path and parses it. Returns nothing (and logs which file and
// why) if the file cannot be read or is not a glTF file with all buffers inside it.
std::optional<SceneData> LoadSceneData(const VirtualFileSystem& fileSystem, std::string_view path);

} // namespace ezse

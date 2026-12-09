#pragma once

#include "EZSE/Engine/Resources/SceneData.h"

#include <cstdint>
#include <optional>
#include <span>

namespace ezse {

// Reads a glTF 2.0 file that is already in memory, .glb or .gltf, with all buffers inside the file.
// Returns nothing (and logs why) if the bytes are not such a file.
std::optional<SceneData> ParseGltf(std::span<const std::uint8_t> fileBytes);

} // namespace ezse

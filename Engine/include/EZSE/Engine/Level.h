#pragma once

#include "EZSE/Engine/Components/Transform.h"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ezse {

class Engine;

// A place in a level that means something to the game, such as where a player starts.
struct LevelMarker {
    std::string name; // of the node, with its prefix
    // In the world: the middle of the bottom of the mesh, wherever the origin of the object is,
    // turned like the node. The scale is 1.
    Transform transform;
};

// What the game gets from a level, besides the entities.
struct Level {
    std::vector<LevelMarker> markers;
};

// Loads the level, a glTF file, at a virtual path and creates an entity for each submesh of each
// node that has a mesh: its Transform in the world and a MeshRenderer with the base color as tint.
// A node named UBX_<name> is not drawn: it becomes the box Collider of the node <name>, or of an
// entity of its own without such a node. Headless, it creates the same entities, without the
// MeshRenderer, so a server has the same colliders.
// A node whose name starts with one of markerPrefixes gets no entity: it comes back as a
// LevelMarker, and the game decides what to do with it. Returns nothing, and logs why, if the file
// cannot be read.
std::optional<Level> LoadLevel(Engine& engine, std::string_view path,
                               std::span<const std::string_view> markerPrefixes = {});

} // namespace ezse

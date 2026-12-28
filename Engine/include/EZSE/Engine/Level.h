#pragma once

#include <string_view>

namespace ezse {

class Engine;

// Loads the level, a glTF file, at a virtual path and creates an entity for each submesh of each
// node that has a mesh: its Transform in the world and a MeshRenderer with the base color as tint.
// A node named UBX_<name> is not drawn: it becomes the box Collider of the node <name>, or of an
// entity of its own without such a node. Headless, it creates the same entities, without the
// MeshRenderer, so a server has the same colliders. Returns false, and logs why, if the file
// cannot be read.
bool LoadLevel(Engine& engine, std::string_view path);

} // namespace ezse

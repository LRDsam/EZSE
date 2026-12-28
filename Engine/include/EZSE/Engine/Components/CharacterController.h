#pragma once

#include "EZSE/Physics/CharacterMovement.h"

#include "EZSE/Math/Vec3.h"

namespace ezse {

// Makes an entity with a capsule Collider and a Velocity move as a character: it stops in front
// of what it hits and slides along it. Keeps whether it stood on the ground after its last move.
struct CharacterController {
    CharacterMoveSettings settings;
    bool grounded = false;        // after the last move; to jump, set it to false as well
    Vec3 groundNormal = Vec3::Up; // of what it stands on; only valid when grounded
};

} // namespace ezse

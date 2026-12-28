#pragma once

#include "EZSE/Math/Vec3.h"

namespace ezse {

// How fast an entity moves, in meters per second, in the world. Moves nothing by itself: a system
// such as the CharacterMovementSystem does.
struct Velocity {
    Vec3 linear;
};

} // namespace ezse

#pragma once

#include "EZSE/Physics/Shapes.h"

namespace ezse {

struct Transform;

// What an entity collides with. With a Transform as well, the PhysicsSyncSystem of the Engine puts
// it in the PhysicsScene. Only a setting, so it can be copied to another entity.
struct Collider {
    // Relative to the entity: the Transform scales, turns and moves it. Its center is how far it
    // lies from the position of the entity.
    Shape shape;
};

// The shape of the collider in the world. A sphere stays round, so it takes the largest scale. A
// box is scaled along its own axes: it only differs from a scaled mesh when the box has its own
// rotation and the scale is not the same on each axis.
Shape WorldShape(const Collider& collider, const Transform& transform);

} // namespace ezse

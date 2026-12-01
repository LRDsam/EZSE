#pragma once

#include "EZSE/Math/Aabb.h"
#include "EZSE/Math/Vec3.h"

#include <variant>

namespace ezse {

// The shapes things collide with, in world space.

// A ball around center.
struct Sphere {
    Vec3 center;
    float radius = 0.0f;
};

// Along the axes: center and half its size on each axis, as DebugDraw::DrawBox. Rotated boxes
// come when a level has walls at an angle.
struct Box {
    Vec3 center;
    Vec3 halfExtents;
};

// Any of the shapes; std::visit picks the code for the one it holds.
using Shape = std::variant<Sphere, Box>;

// The smallest box along the axes around shape.
Aabb ComputeBounds(const Shape& shape);

} // namespace ezse

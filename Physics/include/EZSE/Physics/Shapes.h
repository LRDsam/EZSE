#pragma once

#include "EZSE/Math/Aabb.h"
#include "EZSE/Math/Quat.h"
#include "EZSE/Math/Vec3.h"

#include <variant>

namespace ezse {

// The shapes things collide with. In world space, unless whoever uses them says otherwise.

// A ball around center.
struct Sphere {
    Vec3 center;
    float radius = 0.0f;
};

// Center and half its size on each of its own axes, which rotation turns around the center.
struct Box {
    Vec3 center;
    Vec3 halfExtents;
    Quat rotation; // length 1; the default lies along the axes of the world
};

// Any of the shapes; std::visit picks the code for the one it holds.
using Shape = std::variant<Sphere, Box>;

// The smallest box along the axes around shape.
Aabb ComputeBounds(const Shape& shape);

} // namespace ezse

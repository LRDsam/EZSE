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

// Every point within radius of its core: the segment through center along its own Y axis, which
// rotation turns around the center. A cylinder with a half sphere on each end.
struct Capsule {
    Vec3 center;
    float halfHeight = 0.0f; // half the length of the core, without the half spheres; 0 is a sphere
    float radius = 0.0f;
    Quat rotation; // length 1; the default stands upright along +Y
};

// Any of the shapes; std::visit picks the code for the one it holds.
using Shape = std::variant<Sphere, Box, Capsule>;

// The smallest box along the axes around shape.
Aabb ComputeBounds(const Shape& shape);

// The point of the core of shape that lies furthest along direction (which need not have
// length 1). The core is the center of a sphere, the segment of a capsule, and a box itself.
Vec3 CoreSupport(const Shape& shape, const Vec3& direction);

// How far the shape reaches around its core: radius for a sphere and a capsule, 0 for a box.
float ConvexRadius(const Shape& shape);

} // namespace ezse

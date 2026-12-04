#pragma once

#include "EZSE/Physics/Shapes.h"

#include "EZSE/Math/Vec3.h"

#include <optional>

namespace ezse {

// How far apart two shapes are, and where they come closest.
struct ShapeDistance {
    Vec3 pointA;     // on the surface of a
    Vec3 pointB;     // on the surface of b
    Vec3 normal;     // length 1, from b towards a
    float distance;  // between the surfaces; below 0 when they overlap, by that depth
};

// Empty when the cores themselves touch or overlap.
std::optional<ShapeDistance> ComputeDistance(const Shape& a, const Shape& b);

} // namespace ezse

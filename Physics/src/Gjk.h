#pragma once

#include "EZSE/Math/Vec3.h"
#include "EZSE/Physics/Shapes.h"

#include <array>
#include <optional>

namespace ezse {

// The point of a simplex closest to the origin, as a weighted sum of its vertices.
struct ClosestToOrigin {
    Vec3 point;
    // The weight of each vertex, in the order they were passed (barycentric coordinates); they add
    // up to 1, and the ones a smaller simplex does not use are 0. GJK drops a vertex with weight 0.
    std::array<float, 4> weights{};
};

// The closest points of the cores of two shapes, found by GJK.
struct CoreDistance {
    Vec3 pointA;     // on the core of a
    Vec3 pointB;     // on the core of b
    int iterations;  // how many support points GJK asked for
};

// Where the cores of two shapes first come within the sum of their radii, when a moves along
// direction, found by GJK along a ray.
struct CoreCast {
    float distance;  // how far a moved, in meters
    Vec3 pointA;     // on the core of a, at its place after moving
    Vec3 pointB;     // on the core of b
    int iterations;  // how many support points GJK asked for
};

ClosestToOrigin ClosestOnSegment(const Vec3& a, const Vec3& b);
ClosestToOrigin ClosestOnTriangle(const Vec3& a, const Vec3& b, const Vec3& c);

// When the origin lies inside, point is the origin and all four weights are above 0.
ClosestToOrigin ClosestOnTetrahedron(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d);

// Empty when the cores touch or overlap.
std::optional<CoreDistance> ComputeCoreDistance(const Shape& a, const Shape& b);

// direction has length 1. Empty when a does not touch b within maxDistance.
std::optional<CoreCast> CastCores(const Shape& a, const Vec3& direction, float maxDistance,
                                  const Shape& b);

} // namespace ezse

#pragma once

#include "EZSE/Math/Vec3.h"

#include <array>

namespace ezse {

// The point of a simplex closest to the origin, as a weighted sum of its vertices.
struct ClosestToOrigin {
    Vec3 point;
    // The weight of each vertex, in the order they were passed (barycentric coordinates); they add
    // up to 1, and the ones a smaller simplex does not use are 0. GJK drops a vertex with weight 0.
    std::array<float, 4> weights{};
};

ClosestToOrigin ClosestOnSegment(const Vec3& a, const Vec3& b);
ClosestToOrigin ClosestOnTriangle(const Vec3& a, const Vec3& b, const Vec3& c);
// When the origin lies inside, point is the origin and all four weights are above 0.
ClosestToOrigin ClosestOnTetrahedron(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d);

} // namespace ezse

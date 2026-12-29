#include "Gjk.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>

namespace ezse {

namespace {

// Two vertices closer together than 1 micrometer (this squared) are the same point. Far below
// what GJK tells apart, and far above where dividing by the distance goes wrong.
constexpr float c_samePointDistanceSquared = 1e-12f;

// GJK almost always finishes in a few steps; when rounding keeps it from settling, it stops after
// this many support points and gives the best answer so far, which is never closer than the truth.
constexpr int c_maxIterations = 32;

// GJK stops once a new support point would bring v less than 0.001 of |v| closer (this squared).
// Relative, because at large distances an absolute limit falls below what a float can tell apart.
constexpr float c_relativeToleranceSquared = 1e-6f;

// Cores closer together than 0.01 mm (this squared) touch: there is no direction between them to
// trust.
constexpr float c_touchingDistanceSquared = 1e-10f;

// A triangle whose angle at a has a sine below 0.0001 (this squared) is flat: a segment or a
// point. The same for a tetrahedron and the angle between ad and the plane of a, b and c.
// Relative to the sides, so it holds for any size.
constexpr float c_flatSineSquared = 1e-8f;

// A cast stops once the cores come within the sum of the radii plus 0.1 mm. Absolute, unlike the
// tolerance of the distance: at that moment the cores are always about the radii apart, never far.
constexpr float c_castTolerance = 1e-4f;

// The faces of a tetrahedron a, b, c, d as indices: three vertices, then the one across from them.
constexpr std::array<std::array<std::size_t, 4>, 4> c_tetrahedronFaces{{
    {0, 1, 2, 3},
    {0, 2, 3, 1},
    {0, 3, 1, 2},
    {1, 3, 2, 0},
}};

// Whether the origin lies on the other side of the plane through p, q and r than s does. With s
// as the reference, the order of p, q and r does not matter. On the plane counts as inside.
bool OriginOutside(const Vec3& p, const Vec3& q, const Vec3& r, const Vec3& s) {
    const Vec3 normal = Cross(q - p, r - p);
    return Dot(-p, normal) * Dot(s - p, normal) < 0.0f;
}

// A vertex of the simplex: a point of the Minkowski difference a - b of the cores, and the points
// of a and b it was made from. The weights that give the closest point on the simplex give the
// closest points on the cores from these.
struct SimplexVertex {
    Vec3 w;   // onA - onB
    Vec3 onA; // the support point of the core of a
    Vec3 onB; // the support point of the core of b
};

} // namespace

ClosestToOrigin ClosestOnSegment(const Vec3& a, const Vec3& b) {
    const Vec3 ab = b - a;
    const float lengthSquared = Dot(ab, ab);
    if (lengthSquared < c_samePointDistanceSquared) {
        // a and b are (almost) the same point: the segment is that point.
        return ClosestToOrigin{.point = a, .weights = {1.0f, 0.0f}};
    }
    // Where the origin projects onto the line through a and b, as a part of the segment: 0 at a,
    // 1 at b. Dividing by the squared length both undoes the length of ab in the Dot and turns
    // the projection into that part. Outside the segment the nearest end is the closest point.
    const float t = std::clamp(Dot(-a, ab) / lengthSquared, 0.0f, 1.0f);
    return ClosestToOrigin{.point = a + ab * t, .weights = {1.0f - t, t}};
}

ClosestToOrigin ClosestOnTriangle(const Vec3& a, const Vec3& b, const Vec3& c) {
    // The origin lies in the region of a vertex, an edge or the face; the regions are tested in
    // this order, and the first that holds gives the answer (Ericson, Real-Time Collision
    // Detection 5.1.5, with the origin for p). The d's tell on which side of each vertex the
    // origin lies along ab and ac.
    const Vec3 ab = b - a;
    const Vec3 ac = c - a;

    // A flat triangle has no face to project onto, and some of the divisions below would be by 0.
    // Its closest point lies on one of its edges. |Cross(ab, ac)|^2 is |ab|^2 |ac|^2 sin^2 of the
    // angle at a; with <=, three vertices at the same place count as flat too.
    const Vec3 normal = Cross(ab, ac);
    if (Dot(normal, normal) <= c_flatSineSquared * Dot(ab, ab) * Dot(ac, ac)) {
        const ClosestToOrigin onAb = ClosestOnSegment(a, b);
        const ClosestToOrigin onAc = ClosestOnSegment(a, c);
        const ClosestToOrigin onBc = ClosestOnSegment(b, c);
        ClosestToOrigin closest{.point = onAb.point,
                                .weights = {onAb.weights[0], onAb.weights[1], 0.0f}};
        if (Dot(onAc.point, onAc.point) < Dot(closest.point, closest.point)) {
            closest = {.point = onAc.point, .weights = {onAc.weights[0], 0.0f, onAc.weights[1]}};
        }
        if (Dot(onBc.point, onBc.point) < Dot(closest.point, closest.point)) {
            closest = {.point = onBc.point, .weights = {0.0f, onBc.weights[0], onBc.weights[1]}};
        }
        return closest;
    }

    // Vertex a: behind a along both edges that start there.
    const float d1 = Dot(ab, -a);
    const float d2 = Dot(ac, -a);
    if (d1 <= 0.0f && d2 <= 0.0f) {
        return ClosestToOrigin{.point = a, .weights = {1.0f, 0.0f, 0.0f}};
    }

    // Vertex b: past b along ab, and no further along ac than b is.
    const float d3 = Dot(ab, -b);
    const float d4 = Dot(ac, -b);
    if (d3 >= 0.0f && d4 <= d3) {
        return ClosestToOrigin{.point = b, .weights = {0.0f, 1.0f, 0.0f}};
    }

    // va, vb and vc are the weights of a, b and c in the face before dividing: the signed area of
    // the part of the triangle across from that vertex. Below 0, the origin lies outside the edge
    // across from it. Edge ab: outside it, and between a and b.
    const float vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f) {
        const float v = d1 / (d1 - d3);
        return ClosestToOrigin{.point = a + ab * v, .weights = {1.0f - v, v, 0.0f}};
    }

    // Vertex c: past c along ac, and no further along ab than c is.
    const float d5 = Dot(ab, -c);
    const float d6 = Dot(ac, -c);
    if (d6 >= 0.0f && d5 <= d6) {
        return ClosestToOrigin{.point = c, .weights = {0.0f, 0.0f, 1.0f}};
    }

    // Edge ac: outside it, and between a and c.
    const float vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f) {
        const float w = d2 / (d2 - d6);
        return ClosestToOrigin{.point = a + ac * w, .weights = {1.0f - w, 0.0f, w}};
    }

    // Edge bc: outside it, and between b and c.
    const float va = d3 * d6 - d5 * d4;
    if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f) {
        const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        return ClosestToOrigin{.point = b + (c - b) * w, .weights = {0.0f, 1.0f - w, w}};
    }

    // The face: the three areas together are the whole triangle.
    const float v = vb / (va + vb + vc);
    const float w = vc / (va + vb + vc);
    return ClosestToOrigin{.point = a + ab * v + ac * w, .weights = {1.0f - v - w, v, w}};
}

ClosestToOrigin ClosestOnTetrahedron(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) {
    // Outside the plane of a face, the closest point lies on that face; the origin can be outside
    // two or three faces at once, so the nearest of those wins. Outside none, it is inside
    // (Ericson, Real-Time Collision Detection 5.1.6, with the origin for p).
    const Vec3 ab = b - a;
    const Vec3 ac = c - a;
    const Vec3 ad = d - a;

    // A flat tetrahedron has no inside, and the weights of the inside would divide by its volume,
    // which is 0. Its closest point lies on one of its faces. Dot(ad, Cross(ab, ac)) is six times
    // the signed volume, and its square is |n|^2 |ad|^2 sin^2 of the angle between ad and the plane
    // of a, b and c; with <=, a line or a point for a, b and c counts as flat too.
    const Vec3 normal = Cross(ab, ac);
    const float volume = Dot(ad, normal);
    const bool flat = volume * volume <= c_flatSineSquared * Dot(normal, normal) * Dot(ad, ad);

    const std::array<Vec3, 4> vertices{a, b, c, d};
    ClosestToOrigin closest{};
    float closestDistanceSquared = std::numeric_limits<float>::max();
    for (const std::array<std::size_t, 4>& face : c_tetrahedronFaces) {
        if (!flat && !OriginOutside(vertices[face[0]], vertices[face[1]], vertices[face[2]],
                                    vertices[face[3]])) {
            continue;
        }
        const ClosestToOrigin onFace =
            ClosestOnTriangle(vertices[face[0]], vertices[face[1]], vertices[face[2]]);
        const float distanceSquared = Dot(onFace.point, onFace.point);
        if (distanceSquared < closestDistanceSquared) {
            closestDistanceSquared = distanceSquared;
            // The weights of the face go to its vertices; the one across from it gets 0.
            closest = ClosestToOrigin{.point = onFace.point};
            for (std::size_t i = 0; i < 3; ++i) {
                closest.weights[face[i]] = onFace.weights[i];
            }
        }
    }
    if (closestDistanceSquared < std::numeric_limits<float>::max()) {
        return closest;
    }

    // Inside: the weight of a vertex is the volume of the tetrahedron with the origin in its
    // place, divided by the whole volume, like the areas of a triangle. Dot(q - p, Cross(r - p,
    // s - p)) is six times the volume of p, q, r, s, and volume is that of a, b, c, d.
    const float weightA = Dot(b, Cross(c, d)) / volume;
    const float weightB = Dot(-a, Cross(ac, ad)) / volume;
    const float weightC = Dot(ab, Cross(-a, ad)) / volume;
    return ClosestToOrigin{
        .point = Vec3{},
        .weights = {weightA, weightB, weightC, 1.0f - weightA - weightB - weightC}};
}

std::optional<CoreDistance> ComputeCoreDistance(const Shape& a, const Shape& b) {
    // GJK (van den Bergen): v is the point of the Minkowski difference a - b of the cores closest
    // to the origin found so far, and |v| the distance of the cores. Each round asks for the point
    // of a - b furthest towards the origin, adds it to the simplex, and keeps only the part of the
    // simplex closest to the origin. Any point of a - b will do to start with.
    const Vec3 direction = Vec3::Right;
    Vec3 onA = CoreSupport(a, direction);
    Vec3 onB = CoreSupport(b, -direction);
    Vec3 v = onA - onB;
    std::array<SimplexVertex, 4> simplex;
    simplex[0] = SimplexVertex{.w = v, .onA = onA, .onB = onB};
    int simplexCount = 1;
    if (Dot(v, v) < c_touchingDistanceSquared) {
        return std::nullopt;
    }

    // The best answer so far, which is also what an early stop returns. The first support point
    // counts too.
    CoreDistance coreDistance{.pointA = onA, .pointB = onB, .iterations = 1};
    for (int i = 0; i < c_maxIterations; ++i) {
        // The point of a - b furthest along -v: the furthest of a along -v, minus the furthest of
        // b along v.
        onA = CoreSupport(a, -v);
        onB = CoreSupport(b, v);
        ++coreDistance.iterations;
        const Vec3 w = onA - onB;

        // |v| is an upper bound of the distance and Dot(v, w) / |v| a lower bound. When they are
        // this close, no new point can bring v much closer.
        if (Dot(v, v) - Dot(v, w) <= c_relativeToleranceSquared * Dot(v, v)) {
            return coreDistance;
        }

        simplex[simplexCount] = SimplexVertex{.w = w, .onA = onA, .onB = onB};
        ++simplexCount;

        ClosestToOrigin closest;
        switch (simplexCount) {
            case 2: closest = ClosestOnSegment(simplex[0].w, simplex[1].w); break;
            case 3: closest = ClosestOnTriangle(simplex[0].w, simplex[1].w, simplex[2].w); break;
            case 4:
                closest =
                    ClosestOnTetrahedron(simplex[0].w, simplex[1].w, simplex[2].w, simplex[3].w);
                // The origin lies inside the tetrahedron, so inside a - b: the cores overlap.
                if (closest.weights[0] > 0.0f && closest.weights[1] > 0.0f &&
                    closest.weights[2] > 0.0f && closest.weights[3] > 0.0f) {
                    return std::nullopt;
                }
                break;
        }

        // In exact numbers v only gets closer; when it does not, rounding made this round
        // unreliable, and the previous answer is the best there is. coreDistance still holds it:
        // it only changes below.
        if (Dot(closest.point, closest.point) >= Dot(v, v)) {
            return coreDistance;
        }

        // The vertices the closest point uses stay, moved to the front in the same order; a vertex
        // with weight 0 adds nothing to it and goes. The weights are read by their old index, which
        // is never behind where a kept vertex is written, so moving in place is safe. The same
        // weights give the closest points on the cores.
        Vec3 pointA{};
        Vec3 pointB{};
        int keptCount = 0;
        for (int j = 0; j < simplexCount; ++j) {
            const float weight = closest.weights[j];
            if (weight > 0.0f) {
                pointA = pointA + simplex[j].onA * weight;
                pointB = pointB + simplex[j].onB * weight;
                simplex[keptCount] = simplex[j];
                ++keptCount;
            }
        }
        simplexCount = keptCount;
        coreDistance.pointA = pointA;
        coreDistance.pointB = pointB;
        v = closest.point;

        if (Dot(v, v) < c_touchingDistanceSquared) {
            return std::nullopt;
        }
    }
    // Rounding kept GJK from settling; the best answer so far is still a valid upper bound.
    return coreDistance;
}

std::optional<CoreCast> CastCores(const Shape& a, const Vec3& direction, float maxDistance,
                                  const Shape& b) {
    // GJK along a ray (van den Bergen): a moved over distance along direction is a plus that
    // offset, so a point w of the Minkowski difference a - b of the unmoved cores is
    // w + direction * distance for the moved ones. v is the point of that difference closest to
    // the origin, so pointA - pointB on the moved cores, from b towards a. Whenever a support
    // point shows the cores are further apart than the radii, distance moves up to where they
    // would touch on its plane, which is never past where a first touches b.
    const float radius = ConvexRadius(a) + ConvexRadius(b);

    // Any point of a - b will do to start with. The simplex keeps the points of the unmoved a.
    Vec3 onA = CoreSupport(a, direction);
    Vec3 onB = CoreSupport(b, -direction);
    Vec3 v = onA - onB;
    std::array<SimplexVertex, 4> simplex;
    simplex[0] = SimplexVertex{.w = v, .onA = onA, .onB = onB};
    int simplexCount = 1;

    // The answer so far, which is also what a stop returns; its distance is how far a has moved.
    // The first support point counts too.
    CoreCast coreCast{.distance = 0.0f, .pointA = onA, .pointB = onB, .iterations = 1};
    if (Length(v) <= radius + c_castTolerance) {
        return coreCast;
    }

    for (int i = 0; i < c_maxIterations; ++i) {
        // The point of a - b furthest along -v, as in ComputeCoreDistance.
        onA = CoreSupport(a, -v);
        onB = CoreSupport(b, v);
        ++coreCast.iterations;
        const Vec3 w = onA - onB;

        // Dot(v, w + offset) / |v| is a lower bound of how far apart the moved cores are. While
        // that is more than the radii, a can move on, up to where the plane through this point
        // lies the radii from it.
        bool moved = false;
        const float gap = Dot(v, w + direction * coreCast.distance) - radius * Length(v);
        if (gap > 0.0f) {
            // v points from b towards a: moving along it, or across it, never closes the gap.
            const float closing = Dot(v, direction);
            if (closing >= 0.0f) {
                return std::nullopt;
            }
            coreCast.distance -= gap / closing;
            if (coreCast.distance > maxDistance) {
                return std::nullopt;
            }
            moved = true;
        }

        simplex[simplexCount] = SimplexVertex{.w = w, .onA = onA, .onB = onB};
        ++simplexCount;

        // The vertices as points of the difference of the moved cores.
        const Vec3 offset = direction * coreCast.distance;
        ClosestToOrigin closest;
        switch (simplexCount) {
            case 2: closest = ClosestOnSegment(simplex[0].w + offset, simplex[1].w + offset); break;
            case 3:
                closest = ClosestOnTriangle(simplex[0].w + offset, simplex[1].w + offset,
                                            simplex[2].w + offset);
                break;
            case 4:
                // With the origin inside, the cores overlap here: closest is then the origin with
                // all four weights above 0, and the test at the end of the round gives the hit.
                closest = ClosestOnTetrahedron(simplex[0].w + offset, simplex[1].w + offset,
                                               simplex[2].w + offset, simplex[3].w + offset);
                break;
        }

        // As in ComputeCoreDistance, but only while a stays where it was: after moving, v belongs
        // to another place, and the new one may well be further away.
        if (!moved && Dot(closest.point, closest.point) >= Dot(v, v)) {
            return coreCast;
        }

        // Keep the vertices the closest point uses, as in ComputeCoreDistance. The point on a
        // gets the offset, because a has moved.
        Vec3 pointA{};
        Vec3 pointB{};
        int keptCount = 0;
        for (int j = 0; j < simplexCount; ++j) {
            const float weight = closest.weights[j];
            if (weight > 0.0f) {
                pointA = pointA + simplex[j].onA * weight;
                pointB = pointB + simplex[j].onB * weight;
                simplex[keptCount] = simplex[j];
                ++keptCount;
            }
        }
        simplexCount = keptCount;
        coreCast.pointA = pointA + offset;
        coreCast.pointB = pointB;
        v = closest.point;

        if (Length(v) <= radius + c_castTolerance) {
            return coreCast;
        }
    }
    // Rounding kept GJK from settling. distance only ever grows up to a plane between the cores,
    // so a stops short of b rather than passing through it.
    return coreCast;
}

} // namespace ezse

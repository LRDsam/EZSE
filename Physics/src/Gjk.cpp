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

// A triangle whose angle at a has a sine below 0.0001 (this squared) is flat: a segment or a
// point. The same for a tetrahedron and the angle between ad and the plane of a, b and c.
// Relative to the sides, so it holds for any size.
constexpr float c_flatSineSquared = 1e-8f;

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

} // namespace ezse

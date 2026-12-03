#include "EZSE/Physics/Shapes.h"

#include <cmath>

namespace ezse {

namespace {

// Not named ComputeBounds: a shape without its own version would convert to Shape, and
// ComputeBounds would then call itself forever.
Aabb BoundsOf(const Sphere& sphere) {
    const Vec3 extent{sphere.radius, sphere.radius, sphere.radius};
    return Aabb{
        .min = sphere.center - extent,
        .max = sphere.center + extent
    };
}

Aabb BoundsOf(const Box& box) {
    // From the center to the middle of three sides of the box, in the world.
    const Vec3 x = Rotate(box.rotation, Vec3{box.halfExtents.x, 0.0f, 0.0f});
    const Vec3 y = Rotate(box.rotation, Vec3{0.0f, box.halfExtents.y, 0.0f});
    const Vec3 z = Rotate(box.rotation, Vec3{0.0f, 0.0f, box.halfExtents.z});
    // Each corner is center +- x +- y +- z. On each axis of the world, the furthest corner is the
    // one where all three point the same way: the sum of their absolute values.
    const Vec3 extent{
        std::abs(x.x) + std::abs(y.x) + std::abs(z.x),
        std::abs(x.y) + std::abs(y.y) + std::abs(z.y),
        std::abs(x.z) + std::abs(y.z) + std::abs(z.z)
    };
    return Aabb{
        .min = box.center - extent,
        .max = box.center + extent
    };
}

Aabb BoundsOf(const Capsule& capsule) {
    // The ends of the core lie at center +- upAxis * halfHeight. On each axis of the world, the
    // furthest end is upAxis' part on that axis, without its sign, times halfHeight. The half
    // sphere around that end reaches radius further on every axis.
    const Vec3 upAxis = Rotate(capsule.rotation, Vec3::Up);
    const Vec3 extents = Vec3{std::abs(upAxis.x), std::abs(upAxis.y), std::abs(upAxis.z)} *
        capsule.halfHeight + Vec3{capsule.radius, capsule.radius, capsule.radius};
    return Aabb{
        .min = capsule.center - extents,
        .max = capsule.center + extents
    };
}

// Named apart from CoreSupport for the same reason as BoundsOf. The core of a sphere is one point,
// so it is the furthest in every direction; its radius is left to ConvexRadius.
Vec3 CoreSupportOf(const Sphere& sphere, const Vec3&) {
    return sphere.center;
}

Vec3 CoreSupportOf(const Box& box, const Vec3& direction) {
    // As the box sees it, every corner is (+-x, +-y, +-z) of halfExtents. How far a corner lies
    // along the direction is the sum of one term per axis, and each term only depends on the sign
    // of that axis: the furthest corner takes the sign of the direction on each axis. On an axis
    // where the direction is 0 both signs are as far; >= keeps it a corner.
    const Vec3 localDirection = Rotate(Conjugate(box.rotation), direction);
    const Vec3 localCorner{
        .x = localDirection.x >= 0.0f ? box.halfExtents.x : -box.halfExtents.x,
        .y = localDirection.y >= 0.0f ? box.halfExtents.y : -box.halfExtents.y,
        .z = localDirection.z >= 0.0f ? box.halfExtents.z : -box.halfExtents.z
    };
    return box.center + Rotate(box.rotation, localCorner);
}

Vec3 CoreSupportOf(const Capsule& capsule, const Vec3& direction) {
    // The ends of the core differ by +-axis * halfHeight, so the one on the side the direction
    // points to along the axis is the furthest. Across the axis both are as far.
    const Vec3 axis = Rotate(capsule.rotation, Vec3::Up);
    if (Dot(axis, direction) >= 0.0f) {
        return capsule.center + axis * capsule.halfHeight;
    }
    return capsule.center - axis * capsule.halfHeight;
}

float ConvexRadiusOf(const Sphere& sphere) {
    return sphere.radius;
}

// A box has sharp edges: all of it is core.
float ConvexRadiusOf(const Box&) {
    return 0.0f;
}

float ConvexRadiusOf(const Capsule& capsule) {
    return capsule.radius;
}

} // namespace

Aabb ComputeBounds(const Shape& shape) {
    return std::visit([](const auto& value) { return BoundsOf(value); }, shape);
}

Vec3 CoreSupport(const Shape& shape, const Vec3& direction) {
    return std::visit([&direction](const auto& value) { return CoreSupportOf(value, direction); },
                      shape);
}

float ConvexRadius(const Shape& shape) {
    return std::visit([](const auto& value) { return ConvexRadiusOf(value); }, shape);
}

} // namespace ezse

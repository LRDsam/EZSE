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

} // namespace

Aabb ComputeBounds(const Shape& shape) {
    return std::visit([](const auto& value) { return BoundsOf(value) ; }, shape);
}

} // namespace ezse

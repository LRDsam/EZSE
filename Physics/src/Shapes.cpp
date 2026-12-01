#include "EZSE/Physics/Shapes.h"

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
    return Aabb{
        .min = box.center - box.halfExtents,
        .max = box.center + box.halfExtents
    };
}

} // namespace

Aabb ComputeBounds(const Shape& shape) {
    return std::visit([](const auto& value) { return BoundsOf(value); }, shape);
}

} // namespace ezse

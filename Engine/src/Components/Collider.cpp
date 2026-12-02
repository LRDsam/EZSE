#include "EZSE/Engine/Components/Collider.h"

#include "EZSE/Engine/Components/Transform.h"

#include "EZSE/Math/Quat.h"
#include "EZSE/Math/Vec3.h"

#include <algorithm>
#include <cmath>
#include <variant>

namespace ezse {

namespace {

// Each part of v times the same part of scale.
Vec3 Scaled(const Vec3& v, const Vec3& scale) {
    return Vec3{v.x * scale.x, v.y * scale.y, v.z * scale.z};
}

// A size cannot be negative, but the scale of a mirrored mesh can.
Vec3 AbsoluteScale(const Transform& transform) {
    return Vec3{std::abs(transform.scale.x),
                std::abs(transform.scale.y),
                std::abs(transform.scale.z)};
}

// Scale, then turn, then move: the same order as ModelMatrix. The scale keeps its sign here, so
// the center of a mirrored mesh moves to the other side too.
Vec3 WorldCenter(const Vec3& center, const Transform& transform) {
    return transform.position + Rotate(transform.rotation, Scaled(center, transform.scale));
}

// All return a Shape: std::visit needs the same type from each.
Shape ToWorld(const Sphere& sphere, const Transform& transform) {
    const Vec3 scale = AbsoluteScale(transform);
    return Sphere{.center = WorldCenter(sphere.center, transform),
                  .radius = sphere.radius * std::max({scale.x, scale.y, scale.z})};
}

Shape ToWorld(const Box& box, const Transform& transform) {
    return Box{.center = WorldCenter(box.center, transform),
               .halfExtents = Scaled(box.halfExtents, AbsoluteScale(transform)),
               // First its own rotation, then that of the entity.
               .rotation = transform.rotation * box.rotation};
}

Shape ToWorld(const Capsule& capsule, const Transform& transform) {
    const Vec3 absScale = AbsoluteScale(transform);
    // The core runs along Y and the capsule stays round across it, so the larger of the other two
    // scales the radius, as for the sphere.
    return Capsule{.center = WorldCenter(capsule.center, transform),
                   .halfHeight = capsule.halfHeight * absScale.y,
                   .radius = capsule.radius * std::max(absScale.x, absScale.z),
                   // First its own rotation, then that of the entity.
                   .rotation = transform.rotation * capsule.rotation};
}

} // namespace

Shape WorldShape(const Collider& collider, const Transform& transform) {
    return std::visit([&transform](const auto& shape) { return ToWorld(shape, transform); },
                      collider.shape);
}

} // namespace ezse

#include "EZSE/Physics/Distance.h"

#include "Gjk.h"

namespace ezse {

std::optional<ShapeDistance> ComputeDistance(const Shape& a, const Shape& b) {
    const std::optional<CoreDistance> cores = ComputeCoreDistance(a, b);
    if (!cores) {
        return std::nullopt;
    }
    // GJK only gives a result when the cores are apart, so dividing by their distance is safe.
    const Vec3 between = cores->pointA - cores->pointB;
    const float coreDistance = Length(between);
    const Vec3 normal = between * (1.0f / coreDistance);

    // Each shape is its core plus everything within its radius, so its surface lies that radius
    // further along the line between the cores, towards the other shape. When they overlap the
    // surface points pass each other, and the distance below 0 is the depth.
    const float radiusA = ConvexRadius(a);
    const float radiusB = ConvexRadius(b);
    return ShapeDistance{.pointA = cores->pointA - normal * radiusA,
                         .pointB = cores->pointB + normal * radiusB,
                         .normal = normal,
                         .distance = coreDistance - radiusA - radiusB};
}

} // namespace ezse

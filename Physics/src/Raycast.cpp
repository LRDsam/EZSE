#include "EZSE/Physics/Raycast.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace ezse {

namespace {

// Below this a ray is parallel to a slab: dividing by it would give infinities or NaN.
constexpr float c_parallelEpsilon = 1e-8f;

// Narrows [tEnter, tExit] to where the ray is between min and max on one axis (one "slab" of the
// box). Returns false when the ray misses the slab, so it misses the box. enterAxis becomes axis
// when the ray enters this slab later than the ones before.
bool ClipToSlab(float origin, float direction, float min, float max, int axis,
                float& tEnter, float& tExit, int& enterAxis) {
    if (std::abs(direction) < c_parallelEpsilon) {
        // Parallel to the slab: inside it along the whole ray, or never.
        return origin >= min && origin <= max;
    }
    float t1 = (min - origin) / direction;
    float t2 = (max - origin) / direction;
    if (t1 > t2) {
        std::swap(t1, t2);
    }
    if (t1 > tEnter) {
        tEnter = t1;
        enterAxis = axis;
    }
    tExit = std::min(tExit, t2);
    return tEnter <= tExit;
}

std::optional<RaycastHit> Raycast(const Ray& ray, float maxDistance, const Sphere& sphere) {
    return RaycastSphere(ray, maxDistance, sphere);
}

std::optional<RaycastHit> Raycast(const Ray& ray, float maxDistance, const Box& box) {
    return RaycastBox(ray, maxDistance, box);
}

std::optional<RaycastHit> Raycast(const Ray& ray, float maxDistance, const Capsule& capsule) {
    return RaycastCapsule(ray, maxDistance, capsule);
}

} // namespace

std::optional<RaycastHit> RaycastSphere(const Ray& ray, float maxDistance, const Sphere& sphere) {
    // A point on the ray is origin + t * direction. It lies on the sphere where
    // t^2 + 2b*t + c = 0, with m = origin - center, b = Dot(m, direction) and
    // c = Dot(m, m) - radius^2 (no t^2 factor: direction has length 1).
    const Vec3 centerToOrigin = ray.origin - sphere.center;
    const float c = Dot(centerToOrigin, centerToOrigin) - sphere.radius * sphere.radius;
    if (c <= 0.0f) {
        // The origin is inside the sphere (or on it): a hit at distance 0.
        return RaycastHit{.point = ray.origin, .normal = -ray.direction, .distance = 0.0f};
    }
    const float b = Dot(centerToOrigin, ray.direction);
    if (b > 0.0f) {
        // Outside the sphere and pointing away from it.
        return std::nullopt;
    }
    const float discriminant = b * b - c;
    if (discriminant < 0.0f) {
        // The ray passes the sphere.
        return std::nullopt;
    }
    // The smaller root is where the ray enters the sphere; it is above 0 because c > 0.
    const float t = -b - std::sqrt(discriminant);
    if (t > maxDistance) {
        return std::nullopt;
    }
    const Vec3 point = ray.origin + ray.direction * t;
    return RaycastHit{.point = point,
                      .normal = (point - sphere.center) * (1.0f / sphere.radius),
                      .distance = t};
}

std::optional<RaycastHit> RaycastBox(const Ray& ray, float maxDistance, const Box& box) {
    // The ray as the box sees it: there the box lies along the axes, with its center at 0. Turning
    // keeps lengths, so distances along this ray are the same as along the one in the world.
    const Quat toLocal = Conjugate(box.rotation);
    const Ray localRay{.origin = Rotate(toLocal, ray.origin - box.center),
                       .direction = Rotate(toLocal, ray.direction)};

    // The slab method: the ray is inside the box where it is inside all three slabs at once, from
    // the last slab it enters (tEnter) to the first it leaves (tExit). Starting at 0 and at
    // maxDistance keeps out what lies behind the ray or too far along it.
    const Vec3 min = -box.halfExtents;
    const Vec3 max = box.halfExtents;
    float tEnter = 0.0f;
    float tExit = maxDistance;
    int enterAxis = -1;
    if (!ClipToSlab(localRay.origin.x, localRay.direction.x, min.x, max.x, 0,
                    tEnter, tExit, enterAxis) ||
        !ClipToSlab(localRay.origin.y, localRay.direction.y, min.y, max.y, 1,
                    tEnter, tExit, enterAxis) ||
        !ClipToSlab(localRay.origin.z, localRay.direction.z, min.z, max.z, 2,
                    tEnter, tExit, enterAxis)) {
        return std::nullopt;
    }

    // No slab entered after the origin: the ray starts inside the box.
    if (enterAxis == -1) {
        return RaycastHit{.point = ray.origin, .normal = -ray.direction, .distance = 0.0f};
    }

    // The normal of the face the ray enters through points against the ray on that axis: a ray
    // along +x enters through the -x face. Still as the box sees it.
    Vec3 localNormal{};
    switch (enterAxis) {
    case 0: localNormal.x = localRay.direction.x > 0.0f ? -1.0f : 1.0f; break;
    case 1: localNormal.y = localRay.direction.y > 0.0f ? -1.0f : 1.0f; break;
    default: localNormal.z = localRay.direction.z > 0.0f ? -1.0f : 1.0f; break;
    }
    return RaycastHit{.point = ray.origin + ray.direction * tEnter,
                      .normal = Rotate(box.rotation, localNormal),
                      .distance = tEnter};
}

std::optional<RaycastHit> RaycastCapsule(const Ray& ray, float maxDistance,
                                         const Capsule& capsule) {
    // The ray as the capsule sees it: there its core runs along Y from -halfHeight to +halfHeight,
    // with its center at 0. Turning keeps lengths, so distances along both rays are the same.
    const Quat toLocal = Conjugate(capsule.rotation);
    const Ray localRay{.origin = Rotate(toLocal, ray.origin - capsule.center),
                       .direction = Rotate(toLocal, ray.direction)};

    // The point of the core closest to the origin: straight beside it, or the nearest end when the
    // origin lies above or below the core. The origin is inside within radius of that point.
    const Vec3 closestOnCore{
        0.0f, std::clamp(localRay.origin.y, -capsule.halfHeight, capsule.halfHeight), 0.0f};
    const Vec3 coreToOrigin = localRay.origin - closestOnCore;
    if (Dot(coreToOrigin, coreToOrigin) <= capsule.radius * capsule.radius) {
        // The origin is inside the capsule (or on it): a hit at distance 0.
        return RaycastHit{.point = ray.origin, .normal = -ray.direction, .distance = 0.0f};
    }

    // The side: the cylinder around Y, where x^2 + z^2 = radius^2. As for the sphere, but with only
    // x and z: a t^2 + 2b t + c = 0, with a below 1 when the ray also goes up or down.
    const Vec3 flatOrigin{localRay.origin.x, 0.0f, localRay.origin.z};
    const Vec3 flatDirection{localRay.direction.x, 0.0f, localRay.direction.z};
    const float a = Dot(flatDirection, flatDirection);
    const float b = Dot(flatOrigin, flatDirection);
    const float c = Dot(flatOrigin, flatOrigin) - capsule.radius * capsule.radius;
    // Only from outside the cylinder (c > 0), moving towards its axis (b < 0). A ray along the axis
    // (a near 0), or one starting above or below the core within radius of the axis (c <= 0), can
    // only enter through an end.
    if (a >= c_parallelEpsilon && c > 0.0f && b < 0.0f) {
        const float discriminant = b * b - a * c;
        if (discriminant >= 0.0f) {
            // The smaller root is where the ray enters the cylinder; it is above 0 because c > 0.
            const float t = (-b - std::sqrt(discriminant)) / a;
            const Vec3 localPoint = localRay.origin + localRay.direction * t;
            // Within the height of the core it is on the capsule. Before that the ray was outside
            // the cylinder, so outside both ends as well: this is where it enters.
            if (t <= maxDistance && std::abs(localPoint.y) <= capsule.halfHeight) {
                const Vec3 localNormal =
                    Vec3{localPoint.x, 0.0f, localPoint.z} * (1.0f / capsule.radius);
                return RaycastHit{.point = ray.origin + ray.direction * t,
                                  .normal = Rotate(capsule.rotation, localNormal),
                                  .distance = t};
            }
        }
    }

    // Otherwise the ray enters through an end, or misses. Each end is half a sphere; testing the
    // whole sphere is fine, because its other half lies inside the cylinder, which the ray can
    // only reach through the side or the other end. The nearest of the two wins.
    std::optional<RaycastHit> hit = RaycastSphere(
        localRay, maxDistance,
        Sphere{.center = Vec3{0.0f, capsule.halfHeight, 0.0f}, .radius = capsule.radius});
    const std::optional<RaycastHit> bottomHit = RaycastSphere(
        localRay, maxDistance,
        Sphere{.center = Vec3{0.0f, -capsule.halfHeight, 0.0f}, .radius = capsule.radius});
    if (bottomHit && (!hit || bottomHit->distance < hit->distance)) {
        hit = bottomHit;
    }
    if (!hit) {
        return std::nullopt;
    }
    return RaycastHit{.point = ray.origin + ray.direction * hit->distance,
                      .normal = Rotate(capsule.rotation, hit->normal),
                      .distance = hit->distance};
}

std::optional<RaycastHit> RaycastShape(const Ray& ray, float maxDistance, const Shape& shape) {
    return std::visit(
        [&ray, maxDistance](const auto& value) { return Raycast(ray, maxDistance, value); }, shape);
}

} // namespace ezse

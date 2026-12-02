#pragma once

#include "EZSE/Physics/Ray.h"
#include "EZSE/Physics/Shapes.h"

#include <optional>

namespace ezse {

// The first hit within maxDistance, or nothing. A ray that starts inside the shape hits at
// distance 0, at its origin, with the normal against its direction.
std::optional<RaycastHit> RaycastSphere(const Ray& ray, float maxDistance, const Sphere& sphere);
std::optional<RaycastHit> RaycastBox(const Ray& ray, float maxDistance, const Box& box);
std::optional<RaycastHit> RaycastCapsule(const Ray& ray, float maxDistance, const Capsule& capsule);

// The same, for the shape that the variant holds.
std::optional<RaycastHit> RaycastShape(const Ray& ray, float maxDistance, const Shape& shape);

} // namespace ezse

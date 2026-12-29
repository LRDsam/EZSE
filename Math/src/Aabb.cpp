#include "EZSE/Math/Aabb.h"

#include <algorithm>

namespace ezse {

bool Overlaps(const Aabb& a, const Aabb& b) {
    return a.min.x <= b.max.x && b.min.x <= a.max.x && a.min.y <= b.max.y && b.min.y <= a.max.y &&
           a.min.z <= b.max.z && b.min.z <= a.max.z;
}

Aabb Merge(const Aabb& a, const Aabb& b) {
    const Vec3 min{.x = std::min(a.min.x, b.min.x),
                   .y = std::min(a.min.y, b.min.y),
                   .z = std::min(a.min.z, b.min.z)};
    const Vec3 max{.x = std::max(a.max.x, b.max.x),
                   .y = std::max(a.max.y, b.max.y),
                   .z = std::max(a.max.z, b.max.z)};
    return Aabb{.min = min, .max = max};
}

} // namespace ezse

#include "EZSE/Physics/PhysicsScene.h"

#include "EZSE/Physics/Distance.h"
#include "EZSE/Physics/Raycast.h"

#include "EZSE/Core/Assert.h"
#include "EZSE/Core/Log.h"

// The private core of GJK, from this folder.
#include "Gjk.h"

#include <cmath>

namespace ezse {

namespace {

// How far the length of a direction may be from 1, for rounding in the caller's math.
constexpr float c_lengthTolerance = 0.001f;

} // namespace

PhysicsScene::PhysicsScene(float cellSize) : m_hash(cellSize) {}

ShapeId PhysicsScene::AddShape(Entity entity, const Shape& shape) {
    EZSE_ASSERT(entity != Entity{}, "Cannot add a shape to entity 0");
    std::uint32_t index = 0;
    if (!m_freeIndices.empty()) {
        index = m_freeIndices.back();
        m_freeIndices.pop_back();
    } else {
        index = static_cast<std::uint32_t>(m_slots.size());
        m_slots.emplace_back();
    }
    Slot& slot = m_slots[index];
    slot.shape = shape;
    slot.entity = entity;
    slot.inUse = true;
    ++slot.generation;
    if (slot.generation == 0) {
        // The counter went round, and 0 means "no shape".
        slot.generation = 1;
    }
    m_hash.Insert(index, ComputeBounds(shape));
    return ShapeId{.index = index, .generation = slot.generation};
}

void PhysicsScene::SetShape(ShapeId id, const Shape& shape) {
    Slot& slot = GetSlot(id);
    slot.shape = shape;
    m_hash.Move(id.index, ComputeBounds(shape));
}

void PhysicsScene::RemoveShape(ShapeId id) {
    Slot& slot = GetSlot(id);
    m_hash.Remove(id.index);
    slot.inUse = false;
    m_freeIndices.push_back(id.index);
}

std::optional<RaycastHit> PhysicsScene::Raycast(const Ray& ray, float maxDistance,
                                                const QueryFilter& filter) const {
    std::optional<RaycastHit> nearest;
    SpatialHash::RayWalk rayWalk = m_hash.WalkRay(ray, maxDistance);
    while (const std::optional<std::span<const std::uint32_t>> ids = rayWalk.Next()) {
        for (const std::uint32_t index : *ids) {
            const Slot& slot = m_slots[index];
            if (filter.ignoredEntity == slot.entity) {
                continue;
            }
            const std::optional<RaycastHit> hit = RaycastShape(ray, maxDistance, slot.shape);
            if (hit && (!nearest || hit->distance < nearest->distance)) {
                nearest = hit;
                nearest->entity = slot.entity;
                rayWalk.ClipTo(nearest->distance);
            }
        }
    }
    return nearest;
}

std::optional<RaycastHit> PhysicsScene::ShapeCast(const Shape& shape, const Vec3& direction,
                                                  float maxDistance,
                                                  const QueryFilter& filter) const {
    const float directionLength = Length(direction);
    EZSE_ASSERT(directionLength > 1.0f - c_lengthTolerance &&
                    directionLength < 1.0f + c_lengthTolerance,
                "direction needs to have length 1");
    EZSE_ASSERT(std::isfinite(maxDistance), "maxDistance needs to be finite");

    // Everything the shape passes lies within its bounds at the start and at the end together.
    // A character moves less than a meter per tick, so that is one cell or a few.
    const Aabb beginBounds = ComputeBounds(shape);
    const Aabb endBounds{.min = beginBounds.min + direction * maxDistance,
                         .max = beginBounds.max + direction * maxDistance};
    const Aabb bounds = Merge(beginBounds, endBounds);
    std::vector<std::uint32_t> ids;
    m_hash.Query(bounds, ids);

    std::optional<RaycastHit> nearest;
    for (const std::uint32_t index : ids) {
        const Slot& slot = m_slots[index];
        if (slot.entity == filter.ignoredEntity) {
            continue;
        }
        // Past the nearest hit so far no other shape can be nearer, so the cast need not look
        // further, like ClipTo in Raycast.
        const float limit = nearest ? nearest->distance : maxDistance;
        const std::optional<CoreCast> cast = CastCores(shape, direction, limit, slot.shape);
        if (!cast) {
            continue;
        }

        if (cast->distance == 0.0f) {
            // It starts within the radii: the cast gives no reliable direction there, the
            // distance between the cores does.
            const std::optional<ShapeDistance> start = ComputeDistance(shape, slot.shape);
            if (!start) {
                LogWarn("ShapeCast started with its core inside a shape of entity {}; that shape "
                        "is skipped",
                        slot.entity.id);
                continue;
            }
            // Nothing can be nearer than distance 0.
            return RaycastHit{.entity = slot.entity,
                              .point = start->pointB,
                              .normal = start->normal,
                              .distance = 0.0f};
        }

        if (nearest && cast->distance >= nearest->distance) {
            continue;
        }
        // The cores are the radii apart here, so the direction between them is reliable. The
        // point lies on the surface of the shape that was hit: its core plus its own radius.
        const Vec3 normal = Normalize(cast->pointA - cast->pointB);
        nearest = RaycastHit{.entity = slot.entity,
                             .point = cast->pointB + normal * ConvexRadius(slot.shape),
                             .normal = normal,
                             .distance = cast->distance};
    }
    return nearest;
}

PhysicsScene::Slot& PhysicsScene::GetSlot(ShapeId id) {
    // The size first: the other checks read m_slots[id.index].
    EZSE_ASSERT(id.index < m_slots.size() && m_slots[id.index].inUse &&
                    m_slots[id.index].generation == id.generation,
                "Shape does not exist");
    return m_slots[id.index];
}

} // namespace ezse

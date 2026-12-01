#include "EZSE/Physics/PhysicsScene.h"

#include "EZSE/Physics/Raycast.h"

#include "EZSE/Core/Assert.h"

namespace ezse {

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
    while (const auto ids = rayWalk.Next()) {
        for (const std::uint32_t index : *ids) {
            const Slot& slot = m_slots[index];
            if (filter.ignoredEntity == slot.entity) {
                continue;
            }
            const auto hit = RaycastShape(ray, maxDistance, slot.shape);
            if (hit && (!nearest || hit->distance < nearest->distance)) {
                nearest = hit;
                nearest->entity = slot.entity;
                rayWalk.ClipTo(nearest->distance);
            }
        }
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

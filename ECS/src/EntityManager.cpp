#include "EZSE/ECS/EntityManager.h"

#include "EZSE/Core/Assert.h"

namespace ezse {

Entity EntityManager::CreateEntity() {
    std::uint32_t id = 0;
    if (!m_freeIds.empty()) {
        id = m_freeIds.back();
        m_freeIds.pop_back();
    } else {
        m_slots.emplace_back();
        id = static_cast<std::uint32_t>(m_slots.size());
    }

    Slot& slot = m_slots[id - 1];
    EZSE_ASSERT(!slot.inUse, "Entity id is already in use");
    slot.inUse = true;
    ++slot.generation;
    if (slot.generation == 0) {
        // The counter went round, and 0 is never alive.
        slot.generation = 1;
    }
    return Entity{.id = id, .generation = slot.generation};
}

void EntityManager::DestroyEntity(Entity entity) {
    EZSE_ASSERT(IsAlive(entity), "Entity is not alive");
    m_freeIds.push_back(entity.id);
    m_slots[entity.id - 1].inUse = false;
}

bool EntityManager::IsAlive(Entity entity) const {
    if (entity.id == 0 || entity.id > m_slots.size()) {
        return false;
    }
    const Slot& slot = m_slots[entity.id - 1];
    return slot.inUse && slot.generation == entity.generation;
}

Entity EntityManager::GetLivingEntity(std::uint32_t id) const {
    if (id == 0 || id > m_slots.size() || !m_slots[id - 1].inUse) {
        return Entity{};
    }
    return Entity{.id = id, .generation = m_slots[id - 1].generation};
}

std::uint32_t EntityManager::GetCreatedCount() const {
    return static_cast<std::uint32_t>(m_slots.size());
}

} // namespace ezse

#pragma once

#include "EZSE/ECS/Entity.h"

#include <cstdint>
#include <vector>

namespace ezse {

// Hands out entity ids and remembers which are alive. Used by World; a game uses World.
class EntityManager {
public:
    // Reuses the id that became free last, with a new generation, or else takes the next new id.
    Entity CreateEntity();
    // The entity must be alive (asserts).
    void DestroyEntity(Entity entity);
    // False for id 0, for an id that was never handed out and for a destroyed entity.
    bool IsAlive(Entity entity) const;
    // The living entity with this id, or Entity{} when the id is not in use.
    Entity GetLivingEntity(std::uint32_t id) const;
    // The highest id that was handed out, living or not. Reuse does not count.
    std::uint32_t GetCreatedCount() const;

private:
    struct Slot {
        std::uint32_t generation = 0; // of the last entity that got this id
        bool inUse = false;
    };

    std::vector<Slot> m_slots;            // index: id - 1
    std::vector<std::uint32_t> m_freeIds; // ids that are not in use
};

} // namespace ezse

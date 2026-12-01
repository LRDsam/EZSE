#pragma once

#include "EZSE/Physics/PhysicsScene.h"

#include "EZSE/ECS/Entity.h"
#include "EZSE/ECS/System.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>

namespace ezse {

// Keeps the PhysicsScene the same as the entities with a Transform and a Collider: adds new
// shapes, updates the others and removes those of entities that lost a component or were
// destroyed. The Engine adds it in SimulationGroup::PreUpdate, so every system of the game sees
// the same scene during a tick and a change counts from the next tick. A raycast can therefore
// hit an entity that was destroyed earlier in the same tick: check World::IsAlive before using
// the entity of a hit.
class PhysicsSyncSystem : public System {
public:
    explicit PhysicsSyncSystem(PhysicsScene& scene);

protected:
    void Update(World& world, float deltaTime) override;

private:
    struct EntityHash {
        std::size_t operator()(Entity entity) const {
            return std::hash<std::uint32_t>{}(entity.id);
        }
    };

    PhysicsScene& m_scene;
    // The shape of each entity in the scene. Not in the Collider: after DestroyEntity the
    // component is gone, and then so would be the id needed to remove the shape.
    std::unordered_map<Entity, ShapeId, EntityHash> m_shapes;
};

} // namespace ezse

#include "EZSE/Engine/Systems/PhysicsSyncSystem.h"

#include "EZSE/Engine/Components/Collider.h"
#include "EZSE/Engine/Components/Transform.h"

#include "EZSE/ECS/World.h"

namespace ezse {

PhysicsSyncSystem::PhysicsSyncSystem(PhysicsScene& scene) : m_scene(scene) {}

void PhysicsSyncSystem::Update(World& world, float) {
    // First remove the shapes of entities that lost a component or were destroyed; both no longer
    // have both components. GetEntities cannot tell which those are: they are not in it.
    for (auto it = m_shapes.begin(); it != m_shapes.end();) {
        const Entity entity = it->first;
        if (world.HasComponent<Transform>(entity) && world.HasComponent<Collider>(entity)) {
            ++it;
        } else {
            // Before erase, which also removes the id.
            m_scene.RemoveShape(it->second);
            it = m_shapes.erase(it);
        }
    }

    for (const Entity entity : GetEntities()) {
        const Shape shape = WorldShape(world.GetComponent<Collider>(entity),
                                       world.GetComponent<Transform>(entity));
        const auto found = m_shapes.find(entity);
        if (found == m_shapes.end()) {
            m_shapes.emplace(entity, m_scene.AddShape(entity, shape));
        } else {
            m_scene.SetShape(found->second, shape);
        }
    }
}

} // namespace ezse

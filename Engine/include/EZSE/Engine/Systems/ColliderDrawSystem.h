#pragma once

#include "EZSE/Engine/Debug/DebugDraw.h"

#include "EZSE/ECS/System.h"

namespace ezse {

// Draws every entity with a Transform and a Collider in green, as the PhysicsScene has it, so
// colliders without a mesh can be seen as well. Off by default, and then it draws nothing; switch
// it on through Engine::GetColliderDraw. The Engine adds it when it has a window, in
// SimulationGroup::PreUpdate: it runs each tick right after the PhysicsSyncSystem, before anything
// moves, and shows exactly what a ray hits until the next tick. The mesh of a moving entity is
// drawn between two ticks, so it can differ from its collider.
class ColliderDrawSystem : public System {
public:
    explicit ColliderDrawSystem(DebugDraw& debugDraw);

    void SetEnabled(bool enabled);
    bool IsEnabled() const;

protected:
    void Update(World& world, float deltaTime) override;

private:
    DebugDraw& m_debugDraw;
    bool m_enabled = false;
};

} // namespace ezse

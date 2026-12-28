#pragma once

#include "EZSE/ECS/System.h"

namespace ezse {

class PhysicsScene;

// Moves every entity with a Transform, a Collider with a Capsule, a Velocity and a
// CharacterController through the scene. In the air it adds gravity to the Velocity; on the ground
// the Velocity has no vertical part. How a character speeds up, slows down and jumps is up to the
// game, which sets the Velocity. So the game adds this system, as the last one in
// SimulationGroup::Update, after everything that sets a Velocity.
class CharacterMovementSystem : public System {
public:
    explicit CharacterMovementSystem(const PhysicsScene& scene);

protected:
    void Update(World& world, float deltaTime) override;

private:
    const PhysicsScene& m_scene;
};

} // namespace ezse

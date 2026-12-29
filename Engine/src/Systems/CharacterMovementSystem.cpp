#include "EZSE/Engine/Systems/CharacterMovementSystem.h"

#include "EZSE/Engine/Components/CharacterController.h"
#include "EZSE/Engine/Components/Collider.h"
#include "EZSE/Engine/Components/Transform.h"
#include "EZSE/Engine/Components/Velocity.h"

#include "EZSE/Physics/CharacterMovement.h"
#include "EZSE/Physics/PhysicsScene.h"

#include "EZSE/ECS/World.h"

#include "EZSE/Core/Assert.h"

#include <algorithm>
#include <variant>

namespace ezse {

CharacterMovementSystem::CharacterMovementSystem(const PhysicsScene& scene) : m_scene(scene) {}

void CharacterMovementSystem::Update(World& world, float deltaTime) {
    for (const Entity entity : GetEntities()) {
        auto& transform = world.GetComponent<Transform>(entity);
        const auto& collider = world.GetComponent<Collider>(entity);
        auto& velocity = world.GetComponent<Velocity>(entity);
        auto& controller = world.GetComponent<CharacterController>(entity);

        const Shape worldShape = WorldShape(collider, transform);
        const Capsule* capsule = std::get_if<Capsule>(&worldShape);
        EZSE_ASSERT(capsule != nullptr, "A CharacterController needs a Collider with a Capsule");

        if (controller.grounded) {
            velocity.linear.y = 0.0f;
        } else {
            velocity.linear.y -= controller.settings.gravity * deltaTime;
            velocity.linear.y = std::max(-controller.settings.maxFallSpeed, velocity.linear.y);
        }

        const CharacterMoveResult result =
            MoveCharacter(m_scene, *capsule, velocity.linear, controller.grounded, deltaTime,
                          controller.settings, QueryFilter{.ignoredEntity = entity});

        // The capsule and the entity move together, so its offset from the feet does not matter.
        transform.position = transform.position + result.movement;
        velocity.linear = result.velocity;
        // Walking: a slope only steers this tick's move. Keeping the vertical part it adds would
        // carry the character into the air at the top of the slope.
        if (controller.grounded) {
            velocity.linear.y = 0.0f;
        }
        controller.grounded = result.grounded;
        controller.groundNormal = result.groundNormal;
    }
}

} // namespace ezse

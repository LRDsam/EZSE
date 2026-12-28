#include "EZSE/Engine/Systems/ColliderDrawSystem.h"

#include "EZSE/Engine/Components/Collider.h"
#include "EZSE/Engine/Components/Transform.h"

#include "EZSE/Physics/Shapes.h"

#include "EZSE/ECS/Entity.h"
#include "EZSE/ECS/World.h"

#include "EZSE/Math/Vec3.h"

#include <variant>

namespace ezse {

ColliderDrawSystem::ColliderDrawSystem(DebugDraw& debugDraw) : m_debugDraw(debugDraw) {}

void ColliderDrawSystem::Update(World& world, float) {
    if (!m_enabled) {
        return;
    }
    const Vec3 color{0.0f, 1.0f, 0.0f};
    // Drawn this much larger, in meters: lines exactly on the faces of a mesh would flicker.
    const float margin = 0.02f;

    for (const Entity entity : GetEntities()) {
        const Shape shape = WorldShape(world.GetComponent<Collider>(entity),
                                                   world.GetComponent<Transform>(entity));
        if (const Sphere* sphere = std::get_if<Sphere>(&shape)) {
            m_debugDraw.DrawSphere(sphere->center, sphere->radius + margin, color);
        } else if (const Box* box = std::get_if<Box>(&shape)) {
            m_debugDraw.DrawBox(box->center,
                                box->halfExtents + Vec3{margin, margin, margin},
                                box->rotation,
                                color);
        } else if (const Capsule* capsule = std::get_if<Capsule>(&shape)) {
            m_debugDraw.DrawCapsule(capsule->center,
                                    capsule->halfHeight,
                                    capsule->radius + margin,
                                    capsule->rotation,
                                    color);
        }
    }
}

void ColliderDrawSystem::SetEnabled(bool enabled) {
    m_enabled = enabled;
}

bool ColliderDrawSystem::IsEnabled() const {
    return m_enabled;
}

} // namespace ezse

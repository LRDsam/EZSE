#pragma once

#include "EZSE/Physics/Ray.h"
#include "EZSE/Physics/Shapes.h"
#include "EZSE/Physics/SpatialHash.h"

#include "EZSE/ECS/Entity.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace ezse {

// A shape in a PhysicsScene. The index is reused after RemoveShape; the generation then differs,
// so an old id is not mistaken for the new shape.
struct ShapeId {
    std::uint32_t index = 0;
    // 0 means "no shape".
    std::uint32_t generation = 0;
};

// Which shapes a query sees; by default all of them.
struct QueryFilter {
    // All shapes of this entity are skipped, such as those of whoever fires a ray.
    Entity ignoredEntity;
};

// The collision shapes of one World, with the entity each belongs to, and the questions about
// them. The shapes are in world space.
class PhysicsScene {
public:
    // The size in meters of the cells that find the shapes near a place, above 0.
    explicit PhysicsScene(float cellSize);

    // Entity 0 is not allowed (asserts); an entity can have several shapes.
    ShapeId AddShape(Entity entity, const Shape& shape);

    // Replaces the whole shape: moved, another size or another kind. The id stays valid.
    void SetShape(ShapeId id, const Shape& shape);

    // Afterwards id is no longer valid: using it again asserts.
    void RemoveShape(ShapeId id);

    // The nearest hit within maxDistance (finite, in meters) with its entity, or nothing. Changes
    // nothing, so several threads may call it at once while no other function changes the scene.
    std::optional<RaycastHit> Raycast(const Ray& ray, float maxDistance,
                                      const QueryFilter& filter = {}) const;

    // The nearest place where shape, moved along direction (length 1) up to maxDistance (finite,
    // in meters), first touches another shape, with its entity, or nothing. A shape it starts in
    // gives a hit at distance 0, unless its core is inside: that shape is skipped with a warning.
    // Changes nothing, so several threads may call it at once while no other function changes
    // the scene.
    std::optional<RaycastHit> ShapeCast(const Shape& shape, const Vec3& direction,
                                        float maxDistance, const QueryFilter& filter = {}) const;

private:
    // A place for a shape; it is reused after RemoveShape.
    struct Slot {
        Shape shape;
        Entity entity;
        std::uint32_t generation = 0; // what a ShapeId needs to match; one higher for each AddShape
        bool inUse = false;
    };

    // Asserts that id is a shape in this scene. Only valid until the next AddShape.
    Slot& GetSlot(ShapeId id);

    std::vector<Slot> m_slots;                // index: ShapeId::index, also the id in m_hash
    std::vector<std::uint32_t> m_freeIndices; // places in m_slots that are not in use
    SpatialHash m_hash;
};

} // namespace ezse

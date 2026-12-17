#pragma once

#include "EZSE/ECS/Entity.h"
#include "EZSE/ECS/Query.h"

#include <span>

namespace ezse {

class World;

// The base of every system: a game derives from it and adds it with World::AddSystem, which gives
// it the query of a signature: the entities that have at least those components.
class System {
public:
    virtual ~System() = default;

    // The entities of its query; see Query::GetEntities for how long they stay valid.
    std::span<const Entity> GetEntities() const {
        return m_query->GetEntities();
    }

protected:
    // Called once per run of its phase. deltaTime in seconds: the length of one tick in
    // SystemPhase::Simulation (always the same), the time since the last frame in
    // SystemPhase::Presentation.
    virtual void Update(World& world, float deltaTime) = 0;

private:
    friend class SystemManager;
    friend class World;

    const Query* m_query = nullptr;
};

} // namespace ezse

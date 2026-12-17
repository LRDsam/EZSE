#pragma once

#include "EZSE/ECS/Entity.h"
#include "EZSE/ECS/EntitySet.h"
#include "EZSE/ECS/Signature.h"

#include <span>

namespace ezse {

// The entities that have at least the components of a signature, kept up to date by the World.
// An empty signature has no entities. Owned by the QueryManager; systems and the game hold a
// pointer or reference to it, and share it when their signatures are the same.
class Query {
public:
    // In no fixed order. Valid until the next change of the components or entities of the World:
    // while going through it, do not add or remove components of this signature and do not
    // destroy entities; note them and do it afterwards.
    std::span<const Entity> GetEntities() const;

private:
    friend class QueryManager;

    // Only the QueryManager makes queries, so every query is kept up to date.
    explicit Query(Signature signature);

    const Signature m_signature;
    EntitySet m_entities;
};

} // namespace ezse

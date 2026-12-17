#pragma once

#include "EZSE/ECS/Entity.h"
#include "EZSE/ECS/Query.h"
#include "EZSE/ECS/Signature.h"

#include <memory>
#include <vector>

namespace ezse {

// Owns every query, those of the systems and those made by World::AddQuery, and keeps them up to
// date as entities change. One query per signature.
class QueryManager {
public:
    // The query of this signature, or nullptr if there is none yet.
    Query* Find(Signature signature);
    // A new, empty query. There must be no query of this signature yet (asserts). The reference
    // stays valid as long as the manager.
    Query& Add(Signature signature);

    // Puts the entity in every query whose signature it matches, and takes it out of the others.
    void EntitySignatureChanged(Entity entity, Signature signature);
    // The same for one query only: for a query that was just added.
    static void EntitySignatureChanged(Query& query, Entity entity, Signature signature);
    void EntityDestroyed(Entity entity);

private:
    std::vector<std::unique_ptr<Query>> m_queries;
};

} // namespace ezse

#include "EZSE/ECS/QueryManager.h"

#include "EZSE/Core/Assert.h"

namespace ezse {

Query* QueryManager::Find(Signature signature) {
    for (const std::unique_ptr<Query>& query : m_queries) {
        if (query->m_signature == signature) {
            return query.get();
        }
    }
    return nullptr;
}

Query& QueryManager::Add(Signature signature) {
    EZSE_ASSERT(Find(signature) == nullptr, "A query with this signature already exists");
    // make_unique cannot reach the private constructor. The Query goes into a unique_ptr at once,
    // before the push_back that may throw, so it is never without an owner.
    std::unique_ptr<Query> query(new Query(signature));
    Query& result = *query;
    m_queries.push_back(std::move(query));
    return result;
}

void QueryManager::EntitySignatureChanged(Entity entity, Signature signature) {
    for (const std::unique_ptr<Query>& query : m_queries) {
        EntitySignatureChanged(*query, entity, signature);
    }
}

void QueryManager::EntitySignatureChanged(Query& query, Entity entity, Signature signature) {
    // An empty signature means the query has no entities, not that every entity matches.
    if (query.m_signature.none()) {
        return;
    }
    if ((signature & query.m_signature) == query.m_signature) {
        query.m_entities.Insert(entity);
    } else {
        query.m_entities.Remove(entity);
    }
}

void QueryManager::EntityDestroyed(Entity entity) {
    for (const std::unique_ptr<Query>& query : m_queries) {
        query->m_entities.Remove(entity);
    }
}

} // namespace ezse

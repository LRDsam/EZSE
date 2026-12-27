#include "EZSE/ECS/World.h"

namespace ezse {

Entity World::CreateEntity() {
    return m_entities.CreateEntity();
}

void World::DestroyEntity(Entity entity) {
    EZSE_ASSERT(m_entities.IsAlive(entity), "Entity is already destroyed");
    m_components.EntityDestroyed(entity);
    m_queries.EntityDestroyed(entity);
    m_entities.DestroyEntity(entity);
}

bool World::IsAlive(Entity entity) const {
    return m_entities.IsAlive(entity);
}

void World::Update(SystemPhase systemPhase, float deltaTime) {
    m_systems.Update(*this, systemPhase, deltaTime);
}

void World::AddExistingEntities(Query& query) {
    for (std::uint32_t id = 1; id <= m_entities.GetCreatedCount(); ++id) {
        const Entity entity = m_entities.GetLivingEntity(id);
        if (entity != Entity{}) {
            QueryManager::EntitySignatureChanged(query, entity, m_components.GetSignature(entity));
        }
    }
}

Query& World::GetOrAddQuery(Signature signature) {
    if (Query* query = m_queries.Find(signature)) {
        return *query;
    }
    Query& query = m_queries.Add(signature);
    AddExistingEntities(query);
    return query;
}

const Query& World::AddQuery(Signature signature) {
    return GetOrAddQuery(signature);
}

} // namespace ezse

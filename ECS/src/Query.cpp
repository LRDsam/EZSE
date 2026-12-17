#include "EZSE/ECS/Query.h"

namespace ezse {

Query::Query(Signature signature) : m_signature(signature) {}

std::span<const Entity> Query::GetEntities() const {
    return m_entities.GetEntities();
}

} // namespace ezse

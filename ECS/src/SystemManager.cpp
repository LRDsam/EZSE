#include "EZSE/ECS/SystemManager.h"

namespace ezse {

void SystemManager::Update(World& world, SystemPhase systemPhase, float deltaTime) {
    for (SystemList& group : m_systems[static_cast<std::size_t>(systemPhase)]) {
        for (auto& system : group) {
            system->Update(world, deltaTime);
        }
    }
}

} // namespace ezse

#pragma once

#include <cstdint>

namespace ezse {

// A thing in the World: only a number. What it is comes from its components. Ids start at 1.
// An id is reused after DestroyEntity; the generation then differs, so an old Entity never means
// the new one.
struct Entity {
    // 0 means "no entity".
    std::uint32_t id = 0;
    // Starts at 1 for a new id.
    std::uint32_t generation = 0;

    bool operator==(const Entity&) const = default;
};

} // namespace ezse

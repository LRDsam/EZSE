#include "EZSE/Engine/Resources/MeshData.h"

#include "EZSE/Core/Log.h"

#include <cstddef>

namespace ezse {

bool ValidateMeshData(const MeshData& data, std::string_view name) {
    if (data.vertices.empty()) {
        LogError("Mesh '{}' has no vertices", name);
        return false;
    }
    if (data.indices.empty()) {
        LogError("Mesh '{}' has no indices", name);
        return false;
    }
    if (data.indices.size() % 3 != 0) {
        LogError("Mesh '{}' has {} indices, not a multiple of 3", name, data.indices.size());
        return false;
    }
    for (std::size_t i = 0; i < data.indices.size(); ++i) {
        if (data.indices[i] >= data.vertices.size()) {
            LogError("Mesh '{}' has index {} at position {}, past its {} vertices", name,
                     data.indices[i], i, data.vertices.size());
            return false;
        }
    }
    return true;
}

} // namespace ezse

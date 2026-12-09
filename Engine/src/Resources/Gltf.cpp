#include "EZSE/Engine/Resources/Gltf.h"

#include "EZSE/Core/Log.h"

#include "cgltf.h"

#include <memory>
#include <string_view>

namespace ezse {

namespace {

// Frees the data of cgltf when the unique_ptr that holds it goes away.
struct DataCloser {
    void operator()(cgltf_data* data) const { cgltf_free(data); }
};

} // namespace

std::optional<SceneData> ParseGltf(std::span<const std::uint8_t> fileBytes) {
    const cgltf_options options{};
    cgltf_data* dataPtr = nullptr;

    cgltf_result result = cgltf_parse(&options, fileBytes.data(), fileBytes.size(), &dataPtr);
    if (result != cgltf_result_success) {
        LogError("Failed to parse glTF (cgltf_result {})", static_cast<int>(result));
        return std::nullopt;
    }

    const std::unique_ptr<cgltf_data, DataCloser> data(dataPtr);
    result = cgltf_validate(data.get());
    if (result != cgltf_result_success) {
        LogError("The glTF file is not valid (cgltf_result {})", static_cast<int>(result));
        return std::nullopt;
    }

    // Only buffers inside the file: the binary chunk of a .glb (no uri) or a data: uri. Without a
    // path, cgltf would look for any other file relative to the working directory.
    for (cgltf_size i = 0; i < data->buffers_count; ++i) {
        const char* uri = data->buffers[i].uri;
        if (uri != nullptr && !std::string_view(uri).starts_with("data:")) {
            LogError("The glTF buffer '{}' is in another file; only .glb or data: uris work", uri);
            return std::nullopt;
        }
    }

    result = cgltf_load_buffers(&options, data.get(), nullptr);
    if (result != cgltf_result_success) {
        LogError("Failed to load the buffers of the glTF file (cgltf_result {})",
            static_cast<int>(result));
        return std::nullopt;
    }

    SceneData scene;

    return scene;
}

} // namespace ezse

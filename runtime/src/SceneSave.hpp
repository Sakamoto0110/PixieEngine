#pragma once

#include "pixie/runtime/Scene.hpp"

#include <cstdio>
#include <optional>

namespace pixie::detail {

// Reserve the same sibling for saves and conversions with exclusive creation. The
// reservation survives closing the stream until rename consumes it. Never truncate
// or clean up a different writer's stage, even after an abandoned save.
class PendingWrite {
public:
    explicit PendingWrite(const std::filesystem::path& path) : stage_(path) {
        stage_ += ".saving";
    }
    PendingWrite(const PendingWrite&) = delete;
    PendingWrite& operator=(const PendingWrite&) = delete;

    ~PendingWrite();
    SceneReport Reserve();
    SceneReport Write(std::string_view text);
    SceneReport Publish(const std::filesystem::path& path, std::string_view recovery = {});

private:
    std::filesystem::path stage_;
    std::FILE* stream_ = nullptr;
    bool owned_ = false;
};

// Internal destination-version policy for text already produced by admitted scene serialization.
// Public callers use SaveSceneFile(World, ComponentTypes, path), which preserves v2 admission.
SceneReport SaveSceneText(std::string_view text, const std::filesystem::path& path,
                          std::optional<std::string_view> expected = std::nullopt);
SceneReport ConvertSceneFile(World& world, const ComponentTypes& types, const std::filesystem::path& path,
                             std::string* converted, std::optional<std::string_view> expected);

} // namespace pixie::detail

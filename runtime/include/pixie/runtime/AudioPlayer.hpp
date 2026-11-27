#pragma once

#include "pixie/runtime/Export.hpp"

#include <filesystem>
#include <memory>
#include <string_view>

namespace pixie {

class World;

// One playback device and a cache of decoded, project-relative clips for the life of a session.
class AudioPlayer {
public:
    PIXIE_RUNTIME_API AudioPlayer();
    PIXIE_RUNTIME_API ~AudioPlayer();
    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    PIXIE_RUNTIME_API void SetFolder(std::filesystem::path folder);
    PIXIE_RUNTIME_API void Reset();
    PIXIE_RUNTIME_API bool Preload(std::string_view file);
    // Playing the same clip again restarts its voice. Different clips mix.
    PIXIE_RUNTIME_API bool Play(std::string_view file, float gain = 1);
    // An already playing loop keeps its playback position when its gain changes.
    PIXIE_RUNTIME_API bool Loop(std::string_view file, float gain = 1);
    PIXIE_RUNTIME_API void SetVolume(float volume);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    std::filesystem::path folder_;
    float volume_ = 1;
};

// Borrowed service from the active ProjectSession. An independent World can have no audio service.
PIXIE_RUNTIME_API AudioPlayer* SceneAudio(World& world);

} // namespace pixie

#pragma once

#include "pixie/runtime/Entity.hpp"
#include "pixie/runtime/Export.hpp"

#include <string>
#include <string_view>

namespace pixie {

class SpriteImages;
class SpriteAnimationPlayback;
class World;

enum class SpriteAnimationMode { Loop, Once };

// Starts at frame zero. An empty clip selects the Sprite's authored clip. An
// atlas reference and clip name are required. Asset lookup is lazy, so this
// also works while a project builds a new World.
PIXIE_RUNTIME_API bool PlaySpriteAnimation(Entity entity, std::string_view clip = {},
                                           SpriteAnimationMode mode = SpriteAnimationMode::Loop);
PIXIE_RUNTIME_API bool RestartSpriteAnimation(Entity entity);
PIXIE_RUNTIME_API bool StopSpriteAnimation(Entity entity);
PIXIE_RUNTIME_API const SpriteAnimationPlayback* GetSpriteAnimation(Entity entity);

// ProjectSession registers this automatically. Standalone Worlds can register
// it with the SpriteImages cache they use for drawing. The cache must outlive
// the World.
PIXIE_RUNTIME_API void AddSpriteAnimationStep(World& world, SpriteImages& images);

// Transient playback for one Sprite. The authored atlas, frame and animation
// stay on Sprite and are saved separately.
class SpriteAnimationPlayback {
public:
    std::string_view Clip() const { return clip_; }
    SpriteAnimationMode Mode() const { return mode_; }
    double Elapsed() const { return elapsed_; }
    bool Finished() const { return finished_; }
    // True for one fixed update after a one-shot reaches its end.
    bool FinishedThisStep() const { return finishedThisStep_; }

private:
    friend PIXIE_RUNTIME_API bool PlaySpriteAnimation(Entity, std::string_view, SpriteAnimationMode);
    friend PIXIE_RUNTIME_API bool RestartSpriteAnimation(Entity);
    friend PIXIE_RUNTIME_API void AddSpriteAnimationStep(World&, SpriteImages&);

    std::string clip_;
    SpriteAnimationMode mode_ = SpriteAnimationMode::Loop;
    double elapsed_ = 0.0;
    bool finished_ = false;
    bool finishedThisStep_ = false;
};

} // namespace pixie

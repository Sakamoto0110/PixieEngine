#include "pixie/runtime/SpriteAnimation.hpp"

#include "pixie/runtime/Sprite.hpp"
#include "pixie/runtime/SpriteImages.hpp"
#include "pixie/runtime/World.hpp"

#include <cmath>
#include <utility>

namespace pixie {

namespace {

struct SpriteAnimationStepInstalled {};
constexpr double kTimeTolerance = 1e-9;

} // namespace

bool PlaySpriteAnimation(Entity entity, std::string_view clip, SpriteAnimationMode mode) {
    const auto* sprite = entity ? entity.TryGet<const Sprite>() : nullptr;
    if (!sprite || !sprite->atlasFrame.IsValid()) return false;
    if (clip.empty()) clip = sprite->atlasFrame.animation;
    if (clip.empty()) return false;
    SpriteAnimationPlayback playback;
    playback.clip_ = clip;
    playback.mode_ = mode;
    entity.Add<SpriteAnimationPlayback>(std::move(playback));
    return true;
}

bool RestartSpriteAnimation(Entity entity) {
    const auto* playback = GetSpriteAnimation(entity);
    return playback && PlaySpriteAnimation(entity, playback->Clip(), playback->Mode());
}

bool StopSpriteAnimation(Entity entity) {
    if (!GetSpriteAnimation(entity)) return false;
    entity.Remove<SpriteAnimationPlayback>();
    return true;
}

const SpriteAnimationPlayback* GetSpriteAnimation(Entity entity) {
    return entity ? entity.TryGet<const SpriteAnimationPlayback>() : nullptr;
}

void AddSpriteAnimationStep(World& world, SpriteImages& images) {
    auto& context = world.Registry().ctx();
    if (context.contains<SpriteAnimationStepInstalled>()) return;
    world.AddSystem(SystemPhase::PreUpdate, "sprite.animation", [&images](World& current, const FrameTime& time, const Input&) {
        const bool advances = std::isfinite(time.delta) && time.delta > 0.0;
        auto& registry = current.Registry();
        for (auto [id, playback] : registry.view<SpriteAnimationPlayback>().each()) {
            playback.finishedThisStep_ = false;
            if (!advances || playback.finished_) continue;
            const auto* sprite = registry.try_get<const Sprite>(id);
            if (!sprite) continue;
            const auto* clip = images.FindAnimation(sprite->atlasFrame, playback.Clip());
            if (!clip) continue;
            const double duration = clip->Duration(sprite->animationFps);
            if (duration <= 0.0) continue;
            if (playback.mode_ == SpriteAnimationMode::Loop) {
                const double next = playback.elapsed_ + std::fmod(time.delta, duration);
                const double elapsed = std::fmod(next, duration);
                playback.elapsed_ = duration - elapsed <= kTimeTolerance ? 0.0 : elapsed;
            } else if (const double next = playback.elapsed_ + time.delta; next + kTimeTolerance >= duration) {
                playback.elapsed_ = duration;
                playback.finished_ = playback.finishedThisStep_ = true;
            } else {
                playback.elapsed_ = next;
            }
        }
    });
    context.emplace<SpriteAnimationStepInstalled>();
}

} // namespace pixie

#include "pixie/runtime/GameplayCamera.hpp"

namespace pixie {
namespace {

struct GameplayCameraState {
    GameplayCameraSelection selection;
};

bool IsValid(GameplayCameraSelection selection) {
    switch (selection.kind) {
    case GameplayCameraKind::Defaults: return selection.entity == 0;
    case GameplayCameraKind::Entity: return selection.entity != 0;
    case GameplayCameraKind::Free: return selection.entity == 0 && selection.scene.value == 0;
    }
    return false;
}

} // namespace

bool SetGameplayCamera(World& world, GameplayCameraSelection selection) {
    if (!IsValid(selection)) return false;
    world.Registry().ctx().insert_or_assign(GameplayCameraState{selection});
    return true;
}

GameplayCameraSelection GetGameplayCamera(const World& world) {
    const auto* state = world.Registry().ctx().find<GameplayCameraState>();
    return state ? state->selection : GameplayCameraSelection{};
}

} // namespace pixie

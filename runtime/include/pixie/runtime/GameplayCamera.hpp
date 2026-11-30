#pragma once

#include "pixie/runtime/Export.hpp"
#include "pixie/runtime/World.hpp"

namespace pixie {

enum class GameplayCameraKind { Defaults, Entity, Free };

struct GameplayCameraSelection {
    GameplayCameraKind kind = GameplayCameraKind::Defaults;
    std::uint64_t entity = 0;
    ScopeId scene;
};

/// Selects a camera for viewports following gameplay. Entity is a stable SceneId; an optional
/// Scene scope supplies a default before the World default. A free camera requires both IDs zero.
/// Malformed choices return false and leave the previous choice in place. Unavailable targets are
/// accepted and handled by the viewport's resolver. This choice belongs to the live World.
PIXIE_RUNTIME_API bool SetGameplayCamera(World& world, GameplayCameraSelection selection);

/// A fresh World selects the authored World default, with the host camera as fallback.
PIXIE_RUNTIME_API GameplayCameraSelection GetGameplayCamera(const World& world);

} // namespace pixie

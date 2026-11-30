#include "pixie/runtime/CameraFollow2D.hpp"

#include "CameraFollow2DInternal.hpp"
#include "pixie/runtime/Transform2D.hpp"
#include "pixie/runtime/World.hpp"

#include <cmath>
#include <utility>

namespace pixie {
namespace {

struct CameraFollowState2D {
    entt::entity target;
    CameraFollow2D follow;
    pxPoint center;
};

std::optional<pxPoint> FollowGoal(const Transform2D* target, pxVec2 offset) {
    if (!target) return std::nullopt;
    const auto goal = target->position + offset;
    if (!std::isfinite(goal.x) || !std::isfinite(goal.y)) return std::nullopt;
    return goal;
}

} // namespace

bool SetCameraFollow2D(Entity camera, Entity target, CameraFollow2D follow) {
    if (!camera || !target || camera == target || &camera.GetWorld() != &target.GetWorld() ||
        !camera.Has<CameraComponent2D>() || !camera.Has<Transform2D>() || !follow.smoothing.IsValid()) {
        return false;
    }
    const auto goal = FollowGoal(target.TryGet<const Transform2D>(), follow.offset);
    if (!goal) return false;
    const auto* previous = camera.TryGet<const CameraFollowState2D>();
    const auto center = previous && follow.smoothing.halfLifeSeconds > 0.0 ? previous->center : *goal;
    camera.Add<CameraFollowState2D>(CameraFollowState2D{target.Id(), follow, center});
    return true;
}

bool ClearCameraFollow2D(Entity camera) {
    return camera && camera.GetWorld().Registry().remove<CameraFollowState2D>(camera.Id()) != 0;
}

void detail::AdvanceCameraFollows2D(World& world, double deltaSeconds) {
    auto& registry = world.Registry();
    const auto* storage = std::as_const(registry).storage<CameraFollowState2D>();
    if (!storage || storage->empty()) return;
    for (auto [id, state] : registry.storage<CameraFollowState2D>().each()) {
        (void)id;
        const auto goal = FollowGoal(registry.try_get<const Transform2D>(state.target), state.follow.offset);
        if (!goal) continue;
        const double weight = state.follow.smoothing.WeightForStep(deltaSeconds);
        state.center = {std::lerp(state.center.x, goal->x, weight), std::lerp(state.center.y, goal->y, weight)};
    }
}

std::optional<pxPoint> detail::CameraFollowCenter2D(const World& world, entt::entity camera) {
    const auto* state = world.Registry().try_get<CameraFollowState2D>(camera);
    return state ? std::optional{state->center} : std::nullopt;
}

} // namespace pixie

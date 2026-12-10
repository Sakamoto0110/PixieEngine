#include "pixie/runtime/CharacterMotor3D.hpp"

namespace pixie {
namespace {

std::optional<pxVec3> SettleOnFloor(const CollisionWorld3D& world, const Capsule3D& capsule,
                                   pxVec3 position, double range) {
    const auto drop = world.MoveCapsule(position, capsule, {0, -range, 0}, 1);
    if (!drop.firstHit || drop.firstHit->normal.y <= 0.5) return std::nullopt;
    // The floor probe is vertical. Sliding along a stair edge belongs to the movement sweep.
    return position - pxVec3(0, drop.firstHit->distance, 0);
}

} // namespace

CharacterMotion3D MoveCharacter3D(const CollisionWorld3D& world, const CharacterMotor3D& motor,
    CharacterMotion3D state, pxVec3 horizontalVelocity, double seconds) {
    if (!std::isfinite(seconds) || seconds <= 0 || !IsFinite3D(horizontalVelocity) ||
        !std::isfinite(motor.gravity) || motor.gravity < 0 ||
        !std::isfinite(motor.stepHeight) || motor.stepHeight < 0) return state;

    horizontalVelocity.y = 0;
    const auto start = state.position;
    auto horizontal = world.MoveCapsule(start, motor.capsule, horizontalVelocity, seconds);
    if (horizontal.firstHit && state.grounded && motor.stepHeight > 0) {
        const auto up = world.MoveCapsule(start, motor.capsule, {0, motor.stepHeight, 0}, 1);
        const auto across = world.MoveCapsule(up.position, motor.capsule, horizontalVelocity, seconds);
        const auto down = SettleOnFloor(world, motor.capsule, across.position, motor.stepHeight + 0.025);
        const auto progress = [&](pxVec3 end) { return glm::dot(end - start, horizontalVelocity); };
        if (down && progress(*down) > progress(horizontal.position) + 1e-8) {
            horizontal.position = *down;
        }
    }

    const bool supported = state.grounded;
    state.verticalVelocity -= motor.gravity * seconds;
    const auto vertical = world.MoveCapsule(horizontal.position, motor.capsule, {0, state.verticalVelocity, 0}, seconds);
    state.position = vertical.position;
    state.verticalVelocity = vertical.velocity.y;
    state.grounded = vertical.grounded;
    if (vertical.firstHit && vertical.firstHit->normal.y > 0.5 && vertical.velocity.y <= 1e-8) {
        state.position = horizontal.position - pxVec3(0, vertical.firstHit->distance, 0);
        state.verticalVelocity = 0;
    }

    // Stay in contact on stair descents and shallow ramps. Airborne actors still fall normally.
    if (!state.grounded && supported && state.verticalVelocity <= 0 && motor.stepHeight > 0) {
        if (const auto settled = SettleOnFloor(world, motor.capsule, state.position, motor.stepHeight)) {
            state.position = *settled;
            state.verticalVelocity = 0;
            state.grounded = true;
        }
    }
    return state;
}

} // namespace pixie

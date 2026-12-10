#pragma once

#include "pixie/runtime/CollisionWorld3D.hpp"

namespace pixie {

struct CharacterMotor3D {
    Capsule3D capsule;
    double gravity = 14;
    double stepHeight = 0.25;
};

struct CharacterMotion3D {
    pxVec3 position{0.0};
    double verticalVelocity = 0;
    bool grounded = false;
};

/// Advances a vertical capsule with gravity and a bounded step-up, sweep, and settle.
PIXIE_RUNTIME_API CharacterMotion3D MoveCharacter3D(const CollisionWorld3D& world, const CharacterMotor3D& motor,
    CharacterMotion3D state, pxVec3 horizontalVelocity, double seconds);

} // namespace pixie

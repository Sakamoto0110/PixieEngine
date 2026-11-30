#pragma once

#include "pixie/runtime/CameraFollow.hpp"
#include "pixie/runtime/Entity.hpp"
#include "pixie/runtime/Export.hpp"

#include <pixie/math/pxVec.hpp>

namespace pixie {

struct CameraFollow2D {
    pxVec2 offset{0.0, 0.0}; // World units, relative to the target position.
    CameraFollowSmoothing smoothing;
};

/// Follows a different live entity with Transform2D in the same World. The camera must have
/// CameraComponent2D and Transform2D. The first binding centers on the target immediately.
/// Rebinding with a positive half-life keeps the current center. A missing target freezes the
/// last center. Invalid inputs leave any existing binding intact. Follow state lives for this
/// camera instance and resolves at the end of World::Step without editing authored transforms.
PIXIE_RUNTIME_API bool SetCameraFollow2D(Entity camera, Entity target, CameraFollow2D follow = {});

/// Removes the binding and returns to using the camera's own transform. Returns true if removed.
PIXIE_RUNTIME_API bool ClearCameraFollow2D(Entity camera);

} // namespace pixie

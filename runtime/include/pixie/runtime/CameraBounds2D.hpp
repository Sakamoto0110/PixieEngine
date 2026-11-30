#pragma once

#include <pixie/pxPoint.hpp>

namespace pixie {

/// Optional world-space limits for a camera entity. Both axes need a finite, positive span.
/// The viewport resolver applies the bounds after resolving any follow position.
struct CameraBounds2D {
    pxPoint minimum;
    pxPoint maximum;
};

} // namespace pixie

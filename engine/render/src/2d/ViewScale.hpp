#pragma once

#include "pixie/render/View.hpp"
#include <cmath>

namespace pixie {

// Nominal world-X pixel density at the center of a 2D view. Used to size world-space
// strokes and the minimum particle radius.
inline double PixelsPerWorldUnit(const View& view) {
    const auto& matrix = view.ViewProjection();
    const auto size = view.Viewport();
    return std::hypot(matrix[0][0] * size.width * 0.5, matrix[0][1] * size.height * 0.5);
}

} // namespace pixie

#pragma once

#include "pixie/render/3d/MeshRenderer3D.hpp"

#include <functional>
#include <string_view>

namespace pixie {

struct WorldFrame3D {
    View view;
    Lighting3D lighting;
};

/// Optional context installed by game code. The callback and any borrowed lighting
/// data must remain valid through the frame. Edit keeps the free preview camera.
struct WorldView3D {
    std::function<WorldFrame3D(FramebufferSize)> frame;
    bool capturesPointer = false;
    GIRequest3D* indirect = nullptr;
    std::function<bool(std::string_view name, std::string_view model)> indirectGeometry;
    std::function<bool(const Light3D&)> indirectLight;
};

} // namespace pixie

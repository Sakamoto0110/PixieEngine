#pragma once

#include "pixie/render/3d/MeshRenderer3D.hpp"

#include <memory>

namespace pixie {

struct GISurface3D {
    std::shared_ptr<const Mesh3D> mesh;
    pxMat4f transform{1.0f};
    pxVec3f diffuse{1.0f};
};

class IndirectLighting3D {
public:
    IndirectLighting3D();
    ~IndirectLighting3D();

    bool NeedsSnapshot(const GIRequest3D& request, const void* world) const;
    GIVolume3D Tick(GIRequest3D& request, const void* world, std::vector<GISurface3D> geometry,
                   std::vector<Light3D> lights);

private:
    struct State;
    std::unique_ptr<State> state_;
    GLuint texture_ = 0;
};

} // namespace pixie

#pragma once

#include "pixie/render/3d/Material3D.hpp"
#include "pixie/render/View.hpp"
#include "pixie/render/gl/GlBuffer.hpp"
#include "pixie/render/gl/GlVertexArray.hpp"
#include "pixie/render/gl/ShaderProgram.hpp"

#include <span>
#include <vector>

namespace pixie {

struct Particle3D {
    pxVec3 position{0.0};
    pxVec4f color{1.0f};
    float diameter = 0.1f;
    float emission = 0.0f;
    bool additive = false;
    float lightRadius = 0.0f;
    float lightIntensity = 0.0f;
    pxVec3 streak{0.0}; // Centerline of a streak in world units. Zero draws a disc.
};

/// Emits eligible point lights into caller-owned storage. Color, alpha and intensity affect the light.
PIXIE_RENDER_API std::size_t CollectParticleLights3D(std::span<const Particle3D> particles,
                                                      std::span<Light3D> output);

/// Instanced soft discs and world-space streaks with depth testing and no depth writes.
class ParticleRenderer3D {
public:
    PIXIE_RENDER_API bool Create();
    PIXIE_RENDER_API void Destroy();
    PIXIE_RENDER_API bool Draw(const View& view, std::span<const Particle3D> particles,
                               pxVec3f ambient = pxVec3f(0.6f), std::span<const Light3D> lights = {});

private:
    struct Billboard {
        pxVec4f centerSize;
        pxVec4f color;
        pxVec3f streak;
    };

    ShaderProgram program_;
    GlVertexArray array_;
    GlBuffer instances_;
    std::vector<const Particle3D*> sorted_;
    std::vector<Billboard> billboards_;
};

} // namespace pixie

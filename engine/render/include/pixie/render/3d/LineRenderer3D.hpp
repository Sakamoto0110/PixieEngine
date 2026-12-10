#pragma once

#include "pixie/render/View.hpp"
#include "pixie/render/gl/GlBuffer.hpp"
#include "pixie/render/gl/GlVertexArray.hpp"
#include "pixie/render/gl/ShaderProgram.hpp"

#include <cstddef>
#include <span>

namespace pixie {

struct LineVertex3D {
    pxVec3f position{0.0f};
    pxVec3f color{1.0f};
};

struct LineSegment3D {
    LineVertex3D first;
    LineVertex3D last;
};

/// Draws opaque, depth-tested, one-pixel lines in one draw with one upload.
/// Use ParticleRenderer3D for instanced, camera-facing markers.
class LineRenderer3D {
public:
    PIXIE_RENDER_API bool Create();
    PIXIE_RENDER_API void Destroy();
    /// Requires a current rendering context and the destination framebuffer.
    PIXIE_RENDER_API bool Draw(const View& view, std::span<const LineSegment3D> segments);
    /// Draws lines on surfaces using a normalized depth bias toward the camera. The line
    /// positions and their screen projection stay fixed. Render opaque scene depth first.
    PIXIE_RENDER_API bool Draw(const View& view, std::span<const LineSegment3D> segments, float depthBias);
    static constexpr float kSurfaceDepthBias = 0.0005f;
    static constexpr std::size_t UploadBytes(std::size_t segmentCount) {
        return sizeof(LineSegment3D) * segmentCount;
    }

private:
    ShaderProgram program_;
    GlVertexArray array_;
    GlBuffer vertices_;
};

} // namespace pixie

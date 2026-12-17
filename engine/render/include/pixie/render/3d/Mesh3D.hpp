#pragma once

#include "pixie/render/Export.hpp"
#include "pixie/render/gl/GlBuffer.hpp"
#include "pixie/render/gl/GlVertexArray.hpp"

#include <pixie/math/pxVec.hpp>

#include <cstdint>
#include <span>
#include <vector>

namespace pixie {

struct MeshVertex3D {
    pxVec3f position{0.0f};
    pxVec3f normal{0.0f, 1.0f, 0.0f};
    pxVec2f uv{0.0f};
};

struct Triangle3D {
    std::uint32_t a, b, c;
};

/// Indexed, counterclockwise triangles. Vertices can be split for hard normals and UV seams.
struct Mesh3D {
    std::vector<MeshVertex3D> vertices;
    std::vector<Triangle3D> triangles;

    PIXIE_RENDER_API bool IsValid() const;
};

/// The box is centered on the origin and the plane lies on XZ with a +Y surface normal.
PIXIE_RENDER_API Mesh3D MakeBoxMesh3D(pxVec3f halfSize);
PIXIE_RENDER_API Mesh3D MakePlaneMesh3D(pxVec2f halfSize);

/// Owns an uploaded copy of the mesh. Create and destroy with the rendering context current.
class MeshBuffer3D {
public:
    PIXIE_RENDER_API bool Create(const Mesh3D& mesh);
    /// Optional glTF tangents, one per vertex. The original vertex format stays usable.
    PIXIE_RENDER_API bool Create(const Mesh3D& mesh, std::span<const pxVec4f> tangents);
    PIXIE_RENDER_API void Destroy();
    bool IsValid() const { return indexCount_ != 0; }

private:
    friend class MeshRenderer3D;

    GlVertexArray array_;
    GlBuffer vertices_;
    GlBuffer indices_;
    GLsizei indexCount_ = 0;
    pxVec3 center_{0.0};
};

} // namespace pixie

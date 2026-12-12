#pragma once

#include "pixie/render/3d/Material3D.hpp"
#include "pixie/render/3d/Mesh3D.hpp"
#include "pixie/render/View.hpp"
#include "pixie/render/gl/ShaderProgram.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

namespace pixie {

struct MeshDraw3D {
    const MeshBuffer3D* mesh = nullptr;
    Transform3D transform;
    VisualMaterial3D material;
    bool castsShadow = true;
    bool receivesShadow = true;
    // Optional shared appearance. Borrowed through Draw, like the mesh and texture.
    const VisualMaterial3D* sharedMaterial = nullptr;
};

struct MeshSurfaceMaps3D {
    const Texture* normal = nullptr;
    const Texture* metallicRoughness = nullptr;
    const Texture* occlusion = nullptr;
    float normalScale = 1.0f;
    float occlusionStrength = 1.0f;
};

/// A mesh placed by an authored node matrix, with borrowed resources and per-draw appearance.
struct MeshPlacement3D {
    const MeshBuffer3D* mesh = nullptr;
    pxMat4 matrix{1.0};
    const VisualMaterial3D* material = nullptr;
    MeshSurfaceMaps3D maps;
    const Texture* label = nullptr;
    pxVec3f tint{1.0f};
    bool castsShadow = true;
    bool receivesShadow = true;
};

/// Use an orthographic light view for a directional light, or perspective for a spot.
struct ShadowView3D {
    View view;
    std::size_t lightIndex = 0;
    float bias = 0.001f;
};

struct Lighting3D {
    pxVec3f ambient{0.22f};
    std::span<const Light3D> lights;
    std::optional<ShadowView3D> shadow;
    std::optional<ShadowView3D> secondaryShadow;
};

class MeshRenderer3D {
public:
    static constexpr std::size_t kMaxLights = 32;

    PIXIE_RENDER_API ~MeshRenderer3D();
    PIXIE_RENDER_API bool Create(int shadowMapSize = 1024);
    PIXIE_RENDER_API void Destroy();

    /// Draws to the current framebuffer. Its depth attachment should be cleared before the first pass.
    PIXIE_RENDER_API bool Draw(const View& view, std::span<const MeshDraw3D> meshes,
                               const Lighting3D& lighting = {});
    PIXIE_RENDER_API bool DrawPlacements(const View& view, std::span<const MeshPlacement3D> meshes,
                                         const Lighting3D& lighting = {});

private:
    struct PreparedDraw {
        MeshPlacement3D placement;
        double viewDepth;
        bool mirrored;
    };

    ShaderProgram color_;
    ShaderProgram depth_;
    GLuint shadowTexture_ = 0;
    GLuint shadowFramebuffer_ = 0;
    int shadowSize_ = 0;
    std::vector<PreparedDraw> draws_;
};

} // namespace pixie

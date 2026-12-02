#pragma once

#include "pixie/core/Spatial3D.hpp"
#include "pixie/render/gl/Texture.hpp"

namespace pixie {

enum class MaterialAlpha3D { Opaque, Mask, Blend };

/// Linear color values. The optional albedo texture is borrowed for the draw.
struct VisualMaterial3D {
    pxVec4f baseColor{1.0f};
    pxVec3f emissive{0.0f};
    const Texture* albedo = nullptr;
    float roughness = 0.7f;
    float metallic = 0.0f;
    float alphaCutoff = 0.5f;
    MaterialAlpha3D alpha = MaterialAlpha3D::Opaque;
    bool doubleSided = false;
    bool albedoPremultiplied = true; // Matches the Engine PNG decoder.
    bool albedoSrgb = false;
    float glassEdgeStrength = 0.0f; // Grazing-angle reflection for blended surfaces, from zero to one.

    static VisualMaterial3D Glass() {
        VisualMaterial3D result;
        result.baseColor = {0.58f, 0.82f, 0.95f, 0.35f};
        result.roughness = 0.12f;
        result.alpha = MaterialAlpha3D::Blend;
        result.glassEdgeStrength = 0.8f;
        return result;
    }
};

enum class LightKind3D { Directional, Point, Spot };

struct Light3D {
    LightKind3D kind = LightKind3D::Point;
    pxVec3 position{0.0};
    pxVec3 direction{0.0, -1.0, 0.0};
    pxVec3f color{1.0f};
    float intensity = 1.0f;
    float range = 10.0f;
    float innerAngleDegrees = 22.0f;
    float outerAngleDegrees = 30.0f;
};

} // namespace pixie

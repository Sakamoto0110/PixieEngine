#pragma once

#include "pixie/runtime/Export.hpp"
#include "pixie/core/Image.hpp"
#include "pixie/render/3d/Material3D.hpp"
#include "pixie/render/3d/Mesh3D.hpp"

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace pixie {

struct StaticModelMaterial3D {
    VisualMaterial3D surface;
    std::optional<std::size_t> baseColorImage;
};

struct StaticModelPart3D {
    Mesh3D mesh;
    std::size_t material = 0;
};

/// CPU-side static model data. Node transforms are baked into the meshes.
struct StaticModel3D {
    std::vector<StaticModelPart3D> parts;
    std::vector<StaticModelMaterial3D> materials;
    std::vector<Image> images;
};

/// A scene placement of a shared static GLB. Angles are in degrees, in X, Y, Z application order.
struct StaticModelInstance3D {
    std::string model;
    bool visible = true;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double rotationX = 0.0;
    double rotationY = 0.0;
    double rotationZ = 0.0;
    double scaleX = 1.0;
    double scaleY = 1.0;
    double scaleZ = 1.0;
    std::string buttonRound;
    std::string buttonSquare;
    std::string buttonRect;
    std::string slotOverrides;
};

/// Imports indexed triangle primitives from the GLB default scene.
/// Base-color images must be embedded PNG, JPEG or WebP. No graphics context is required.
PIXIE_RUNTIME_API std::optional<StaticModel3D> DecodeStaticGlb(std::span<const std::uint8_t> bytes,
                                                             std::string& error);
PIXIE_RUNTIME_API std::optional<StaticModel3D> LoadStaticGlb(const std::filesystem::path& path,
                                                           std::string& error);

} // namespace pixie

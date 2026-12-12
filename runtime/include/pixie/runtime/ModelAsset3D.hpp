#pragma once

#include "pixie/runtime/StaticModel3D.hpp"

namespace pixie {

struct ModelTexture3D {
    std::size_t image = 0;
    int magFilter = 9729;
    int minFilter = 9987;
    int wrapS = 10497;
    int wrapT = 10497;
};

struct ModelMaterial3D {
    std::string name;
    VisualMaterial3D surface;
    std::optional<std::size_t> baseColor, normal, metallicRoughness, occlusion;
    float normalScale = 1.0f;
    float occlusionStrength = 1.0f;
};

struct ModelPrimitive3D {
    Mesh3D mesh;
    std::vector<pxVec4f> tangents;
    std::size_t material = 0;
};

struct ModelNode3D {
    std::string name;
    pxMat4 local{1.0};
    std::optional<std::size_t> parent, mesh;
    std::string extras;
};

enum class ButtonShape3D { Round, Square, Rect };

struct ModelSocket3D {
    std::string id;
    ButtonShape3D shape;
    std::size_t node;
    std::optional<std::size_t> outline, preview;
};

struct ModelButton3D {
    ButtonShape3D shape;
    std::size_t base, cap;
    double pressTravelMeters;
};

/// The default scene, in parent-first order, with shared geometry in mesh space.
struct ModelAsset3D {
    std::vector<ModelNode3D> nodes;
    std::vector<std::vector<ModelPrimitive3D>> meshes;
    std::vector<ModelMaterial3D> materials;
    std::vector<ModelTexture3D> textures;
    std::vector<Image> images;
    std::vector<ModelSocket3D> sockets;
    std::optional<ModelButton3D> button;
};

PIXIE_RUNTIME_API std::optional<ModelAsset3D> DecodeModelGlb(std::span<const std::uint8_t> bytes,
                                                            std::string& error);
PIXIE_RUNTIME_API std::optional<ModelAsset3D> LoadModelGlb(const std::filesystem::path& path,
                                                          std::string& error);

} // namespace pixie

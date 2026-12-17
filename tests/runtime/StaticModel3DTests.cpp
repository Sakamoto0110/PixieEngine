#include "Check.hpp"
#include "pixie/runtime/ModelAsset3D.hpp"

#include "StaticModelGlbFixture.hpp"

using namespace pixie;
using model_fixture::TestGlb;

TEST(StaticGlbImportsTexturedGeometryWithHierarchyAndMirroredWinding) {
    std::string error;
    const auto model = DecodeStaticGlb(TestGlb(2), error);
    CHECK(model && error.empty());
    if (!model) return;
    CHECK(model->parts.size() == 2 && model->materials.size() == 2 && model->images.size() == 1);
    if (model->parts.size() != 2 || model->materials.size() != 2 || model->images.size() != 1) return;
    const auto& mirrored = model->parts[0];
    const auto& translated = model->parts[1];
    CHECK(mirrored.material == 1 && translated.material == 1);
    CHECK(model->materials[1].baseColorImage == 0 && model->materials[1].surface.albedoSrgb);
    CHECK(model->materials[1].surface.emissive == pxVec3f(0));
    CHECK(model->images[0].pixels[0] == 240);
    CHECK(mirrored.mesh.vertices[1].position == pxVec3f(4, 2, 1));
    CHECK(mirrored.mesh.vertices[1].normal == pxVec3f(0, 0, 1));
    CHECK(mirrored.mesh.vertices[1].uv == pxVec2f(1, 0));
    CHECK(mirrored.mesh.triangles[0].b == 2 && mirrored.mesh.triangles[0].c == 1);
    CHECK(translated.mesh.vertices[1].position == pxVec3f(7, 2, 1));
}

TEST(StaticGlbPreservesAuthoredEmissiveColor) {
    std::string error;
    constexpr std::array emission{1.0f, 0.75f, 0.375f};
    const auto model = DecodeStaticGlb(TestGlb(2, {240, 80, 12, 255}, {}, emission), error);
    CHECK(model && error.empty() && model->materials.size() == 2);
    if (model && model->materials.size() == 2)
        CHECK(model->materials[1].surface.emissive == pxVec3f(1, 0.75f, 0.375f));
    constexpr std::array invalid{1.0f, -0.1f, 0.9f};
    CHECK(!DecodeModelGlb(TestGlb(2, {240, 80, 12, 255}, {}, invalid), error) && !error.empty());
}

TEST(StaticGlbRejectsTruncationAndInvalidMeshIndices) {
    std::string error;
    const auto bytes = TestGlb(2);
    CHECK(!DecodeStaticGlb(std::span(bytes).first(bytes.size() - 1), error) && !error.empty());
    CHECK(!DecodeStaticGlb(TestGlb(3), error) && error.find("triangle index") != std::string::npos);
}

TEST(ModelGlbRetainsSocketBranchesMetadataAndSharedMeshes) {
    std::string error;
    const auto model = DecodeModelGlb(TestGlb(2, {240, 80, 12, 255}, "slot_right"), error);
    CHECK(model && error.empty());
    if (!model) return;
    CHECK(model->nodes.size() == 8 && model->meshes.size() == 1 && model->sockets.size() == 2);
    if (model->sockets.size() != 2 || model->nodes.size() != 8) return;
    const auto& left = model->sockets[0];
    const auto& right = model->sockets[1];
    CHECK(left.id == "slot_left" && left.shape == ButtonShape3D::Round && !left.preview);
    CHECK(right.id == "slot_right" && right.shape == ButtonShape3D::Square && right.preview == 7);
    CHECK(model->nodes[left.node].parent == 0 && !model->nodes[left.node].mesh);
    CHECK(model->nodes[right.node].local[3] == pxVec4(2, 0, 0, 1));
    CHECK(model->nodes[right.node].extras.find("\"channel\":7") != std::string::npos);
    CHECK(left.outline == 4 && model->nodes[4].parent == left.node && model->nodes[4].mesh == 0);
    CHECK(right.outline == 6 && model->nodes[6].parent == right.node && model->nodes[6].mesh == 0);
    CHECK(!DecodeModelGlb(TestGlb(2, {240, 80, 12, 255}, "slot_left"), error));
    CHECK(error.find("duplicate GLB socket ID") != std::string::npos);
}

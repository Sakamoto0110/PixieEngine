#include "Check.hpp"
#include "pixie/runtime/StaticModel3D.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <bit>

using namespace pixie;

namespace {

void AppendU32(std::vector<std::uint8_t>& bytes, std::uint32_t word) {
    for (unsigned shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<std::uint8_t>(word >> shift));
}

std::vector<std::uint8_t> TestGlb(std::uint8_t lastIndex) {
    using Json = nlohmann::json;
    auto json = Json::parse(R"json({
        "asset":{"version":"2.0"},
        "scene":0,
        "scenes":[{"nodes":[0]}],
        "nodes":[{"translation":[5,2,1],"children":[1,2]},
                 {"scale":[-1,1,1],"mesh":0},
                 {"translation":[1,0,0],"mesh":0}],
        "meshes":[{"primitives":[{"attributes":{"POSITION":0,"NORMAL":1,"TEXCOORD_0":2},"indices":3,"material":0}]}],
        "materials":[{"pbrMetallicRoughness":{"baseColorFactor":[0.8,0.4,0.2,1],"baseColorTexture":{"index":0}}}],
        "textures":[{"source":0}], "images":[{"mimeType":"image/png","bufferView":4}],
        "buffers":[{"byteLength":0}],
        "bufferViews":[{"buffer":0,"byteLength":36},
                       {"buffer":0,"byteOffset":36,"byteLength":36},
                       {"buffer":0,"byteOffset":72,"byteLength":24},
                       {"buffer":0,"byteOffset":96,"byteLength":6},
                       {"buffer":0,"byteOffset":104,"byteLength":0}],
        "accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},
                     {"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},
                     {"bufferView":2,"componentType":5126,"count":3,"type":"VEC2"},
                     {"bufferView":3,"componentType":5123,"count":3,"type":"SCALAR"}]
    })json");
    std::vector<std::uint8_t> binary;
    for (const float value : {0.f,0.f,0.f, 1.f,0.f,0.f, 0.f,1.f,0.f,
                              0.f,0.f,1.f, 0.f,0.f,1.f, 0.f,0.f,1.f,
                              0.f,0.f, 1.f,0.f, 0.f,1.f}) {
        AppendU32(binary, std::bit_cast<std::uint32_t>(value));
    }
    binary.insert(binary.end(), {0,0, 1,0, lastIndex,0, 0,0});
    const auto png = EncodePng(1, 1, std::array<std::uint8_t, 4>{240, 80, 12, 255});
    binary.insert(binary.end(), png.begin(), png.end());
    json["buffers"][0]["byteLength"] = binary.size();
    json["bufferViews"][4]["byteLength"] = png.size();
    while (binary.size() % 4 != 0) binary.push_back(0);
    auto document = json.dump();
    while (document.size() % 4 != 0) document.push_back(' ');

    std::vector<std::uint8_t> bytes;
    AppendU32(bytes, 0x46546C67);
    AppendU32(bytes, 2);
    AppendU32(bytes, static_cast<std::uint32_t>(28 + document.size() + binary.size()));
    AppendU32(bytes, static_cast<std::uint32_t>(document.size()));
    AppendU32(bytes, 0x4E4F534A);
    bytes.insert(bytes.end(), document.begin(), document.end());
    AppendU32(bytes, static_cast<std::uint32_t>(binary.size()));
    AppendU32(bytes, 0x004E4942);
    bytes.insert(bytes.end(), binary.begin(), binary.end());
    return bytes;
}

} // namespace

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
    CHECK(model->images[0].pixels[0] == 240);
    CHECK(mirrored.mesh.vertices[1].position == pxVec3f(4, 2, 1));
    CHECK(mirrored.mesh.vertices[1].normal == pxVec3f(0, 0, 1));
    CHECK(mirrored.mesh.vertices[1].uv == pxVec2f(1, 0));
    CHECK(mirrored.mesh.triangles[0].b == 2 && mirrored.mesh.triangles[0].c == 1);
    CHECK(translated.mesh.vertices[1].position == pxVec3f(7, 2, 1));
}

TEST(StaticGlbRejectsTruncationAndInvalidMeshIndices) {
    std::string error;
    const auto bytes = TestGlb(2);
    CHECK(!DecodeStaticGlb(std::span(bytes).first(bytes.size() - 1), error) && !error.empty());
    CHECK(!DecodeStaticGlb(TestGlb(3), error) && error.find("triangle index") != std::string::npos);
}

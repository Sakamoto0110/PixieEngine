#include "pixie/runtime/StaticModel3D.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <bit>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace pixie {
namespace {

using Bytes = std::span<const std::uint8_t>;
using Json = nlohmann::json;

constexpr std::uint32_t kMagic = 0x46546C67;
constexpr std::uint32_t kJson = 0x4E4F534A;
constexpr std::uint32_t kBinary = 0x004E4942;
constexpr std::size_t kMaxAssetBytes = 256 * 1024 * 1024;

void Require(bool condition, const char* detail) {
    if (!condition) throw std::runtime_error(detail);
}

Bytes Slice(Bytes bytes, std::size_t offset, std::size_t size) {
    Require(offset <= bytes.size() && size <= bytes.size() - offset, "GLB data extends beyond its containing buffer");
    return bytes.subspan(offset, size);
}

std::uint32_t ReadInteger(Bytes bytes, std::size_t offset, std::size_t width = 4) {
    std::uint32_t value = 0;
    const auto source = Slice(bytes, offset, width);
    for (std::size_t i = 0; i < source.size(); ++i) {
        value |= static_cast<std::uint32_t>(source[i]) << (i * 8);
    }
    return value;
}

std::size_t Number(const Json& object, const char* key) {
    const auto& value = object.at(key);
    Require(value.is_number_unsigned(), "GLB index, count or offset must be a non-negative integer");
    return value.get<std::size_t>();
}

std::size_t Offset(const Json& object) {
    return object.contains("byteOffset") ? Number(object, "byteOffset") : 0;
}

struct Accessor {
    Bytes bytes;
    std::size_t count;
    std::size_t stride;
    std::size_t width;
    bool normalized;

    double Float(std::size_t item, std::size_t lane) const {
        const auto bits = ReadInteger(bytes, item * stride + lane * width, width);
        if (!normalized) return std::bit_cast<float>(bits);
        return static_cast<double>(bits) / (width == 1 ? 255.0 : 65535.0);
    }
};

class GltfReader {
public:
    GltfReader(const Json& json, Bytes buffer) : json_(json), buffer_(buffer) {}

    StaticModel3D Read() {
        Require(json_.at("asset").at("version") == "2.0", "The GLB asset must use glTF 2.0");
        Require(json_.value("extensionsRequired", Json::array()).empty(), "The GLB requires an unsupported extension");
        const auto& buffers = json_.at("buffers");
        Require(buffers.size() == 1 && !buffers.at(0).contains("uri"), "The GLB must contain one embedded buffer");
        buffer_ = Slice(buffer_, 0, Number(buffers.at(0), "byteLength"));
        model_.materials.emplace_back();
        for (const auto& material : json_.value("materials", Json::array())) AddMaterial(material);

        const auto& scene = json_.at("scenes").at(json_.contains("scene") ? Number(json_, "scene") : 0);
        const auto& nodes = json_.at("nodes");
        visited_.resize(nodes.size());
        const auto& roots = scene.at("nodes");
        for (std::size_t i = 0; i < roots.size(); ++i) ReadNode(Index(roots.at(i)), pxMat4(1.0), 0);
        Require(!model_.parts.empty(), "The GLB scene has no supported triangle geometry");
        return std::move(model_);
    }

private:
    static std::size_t Index(const Json& value) {
        Require(value.is_number_unsigned(), "GLB array indices must be non-negative integers");
        return value.get<std::size_t>();
    }

    const Json& View(std::size_t index) const {
        const auto& view = json_.at("bufferViews").at(index);
        Require(Number(view, "buffer") == 0, "GLB buffer views must reference the embedded buffer");
        return view;
    }

    Bytes ViewBytes(const Json& view) const {
        return Slice(buffer_, Offset(view), Number(view, "byteLength"));
    }

    Accessor ReadAccessor(std::size_t index, std::string_view type, std::size_t lanes) const {
        const auto& desc = json_.at("accessors").at(index);
        Require(desc.at("type").get_ref<const std::string&>() == type && !desc.contains("sparse"),
                "Unsupported or sparse GLB accessor");
        const auto component = Number(desc, "componentType");
        const bool normalized = desc.value("normalized", false);
        const bool indices = lanes == 1;
        const bool texcoords = lanes == 2;
        Require((indices && !normalized && (component == 5121 || component == 5123 || component == 5125)) ||
                (!indices && !normalized && component == 5126) ||
                (texcoords && normalized && (component == 5121 || component == 5123)),
                "Unsupported GLB accessor component type");
        const std::size_t width = component == 5121 ? 1 : component == 5123 ? 2 : 4;
        const auto& view = View(Number(desc, "bufferView"));
        const auto bytes = ViewBytes(view);
        const auto offset = Offset(desc);
        const auto elementSize = width * lanes;
        const auto stride = view.contains("byteStride") ? Number(view, "byteStride") : elementSize;
        const auto count = Number(desc, "count");
        Require(stride >= elementSize && stride % width == 0 && (!indices || stride == elementSize) &&
                count > 0 && offset <= bytes.size() && elementSize <= bytes.size() - offset &&
                count - 1 <= (bytes.size() - offset - elementSize) / stride,
                "Invalid GLB accessor range or stride");
        return {bytes.subspan(offset), count, stride, width, normalized};
    }

    void AddMaterial(const Json& material) {
        StaticModelMaterial3D result;
        auto& surface = result.surface;
        const auto pbr = material.value("pbrMetallicRoughness", Json::object());
        const auto color = pbr.value("baseColorFactor", std::array<float, 4>{1, 1, 1, 1});
        surface.baseColor = {color[0], color[1], color[2], color[3]};
        surface.metallic = pbr.value("metallicFactor", 1.0f);
        surface.roughness = pbr.value("roughnessFactor", 1.0f);
        surface.doubleSided = material.value("doubleSided", false);
        surface.alphaCutoff = material.value("alphaCutoff", 0.5f);
        const auto alpha = material.value("alphaMode", std::string("OPAQUE"));
        Require(alpha == "OPAQUE" || alpha == "MASK" || alpha == "BLEND", "Invalid GLB alpha mode");
        if (alpha == "MASK") surface.alpha = MaterialAlpha3D::Mask;
        if (alpha == "BLEND") surface.alpha = MaterialAlpha3D::Blend;
        if (pbr.contains("baseColorTexture")) {
            const auto& info = pbr.at("baseColorTexture");
            Require(info.value("texCoord", 0) == 0, "Only GLB base-color texture coordinates TEXCOORD_0 are supported");
            const auto& texture = json_.at("textures").at(Number(info, "index"));
            const auto source = Number(texture, "source");
            if (const auto existing = imageSlots_.find(source); existing != imageSlots_.end()) {
                result.baseColorImage = existing->second;
            } else {
                const auto& image = json_.at("images").at(source);
                Require(image.value("mimeType", std::string{}) == "image/png", "The GLB base-color image must be an embedded PNG");
                std::string error;
                auto decoded = DecodePng(ViewBytes(View(Number(image, "bufferView"))), error);
                if (!decoded) throw std::runtime_error("GLB base-color PNG: " + error);
                result.baseColorImage = model_.images.size();
                imageSlots_.emplace(source, model_.images.size());
                model_.images.push_back(std::move(*decoded));
            }
            surface.albedoSrgb = true;
        }
        model_.materials.push_back(std::move(result));
    }

    static pxMat4 NodeMatrix(const Json& node) {
        if (node.contains("matrix")) {
            const auto values = node.at("matrix").get<std::array<double, 16>>();
            pxMat4 matrix(1.0);
            for (int column = 0; column < 4; ++column) {
                for (int row = 0; row < 4; ++row) matrix[column][row] = values[static_cast<std::size_t>(column * 4 + row)];
            }
            Require(matrix[0].w == 0 && matrix[1].w == 0 && matrix[2].w == 0 && matrix[3].w == 1,
                    "The GLB node matrix must be affine");
            return matrix;
        }
        const auto t = node.value("translation", std::array<double, 3>{0, 0, 0});
        const auto r = node.value("rotation", std::array<double, 4>{0, 0, 0, 1});
        const auto s = node.value("scale", std::array<double, 3>{1, 1, 1});
        const Transform3D pose{{t[0], t[1], t[2]}, {r[3], r[0], r[1], r[2]}, {s[0], s[1], s[2]}};
        Require(pose.IsValid(), "Invalid GLB node transform");
        return pose.Matrix();
    }

    void ReadNode(std::size_t index, const pxMat4& parent, std::size_t depth) {
        Require(depth < 256 && !visited_.at(index), "The GLB scene contains a repeated node or is nested too deeply");
        visited_[index] = true;
        const auto& node = json_.at("nodes").at(index);
        Require(!node.contains("skin"), "Skinned GLB nodes are unsupported");
        const auto matrix = parent * NodeMatrix(node);
        if (node.contains("mesh")) {
            const auto& mesh = json_.at("meshes").at(Number(node, "mesh"));
            for (const auto& primitive : mesh.at("primitives")) AddPrimitive(primitive, matrix);
        }
        for (const auto& child : node.value("children", Json::array())) ReadNode(Index(child), matrix, depth + 1);
    }

    void AddPrimitive(const Json& primitive, const pxMat4& matrix) {
        Require(primitive.value("mode", 4) == 4 && !primitive.contains("targets"),
                "The GLB importer requires static triangle primitives");
        const auto& attrs = primitive.at("attributes");
        const auto positions = ReadAccessor(Number(attrs, "POSITION"), "VEC3", 3);
        const auto normals = ReadAccessor(Number(attrs, "NORMAL"), "VEC3", 3);
        const auto indices = ReadAccessor(Number(primitive, "indices"), "SCALAR", 1);
        std::optional<Accessor> uv;
        if (attrs.contains("TEXCOORD_0")) uv = ReadAccessor(Number(attrs, "TEXCOORD_0"), "VEC2", 2);
        std::size_t material = 0;
        if (primitive.contains("material")) {
            const auto index = Number(primitive, "material");
            Require(index < model_.materials.size() - 1, "Invalid GLB material index");
            material = index + 1;
        }
        Require(positions.count == normals.count && (!uv || uv->count == positions.count) &&
                (uv || !model_.materials.at(material).baseColorImage) && indices.count % 3 == 0,
                "GLB attribute and index counts are inconsistent, or a textured primitive has no UVs");

        const glm::dmat3 linear(matrix);
        const double orientation = glm::determinant(linear);
        Require(std::isfinite(orientation) && orientation != 0.0, "Singular GLB node transform");
        const auto normalMatrix = glm::transpose(glm::inverse(linear));
        StaticModelPart3D part;
        part.material = material;
        part.mesh.vertices.reserve(positions.count);
        for (std::size_t i = 0; i < positions.count; ++i) {
            const auto point = matrix * pxVec4(positions.Float(i, 0), positions.Float(i, 1), positions.Float(i, 2), 1);
            const auto normal = normalMatrix * pxVec3(normals.Float(i, 0), normals.Float(i, 1), normals.Float(i, 2));
            const pxVec2f texcoord = uv ? pxVec2f(uv->Float(i, 0), uv->Float(i, 1)) : pxVec2f(0.0f);
            part.mesh.vertices.push_back({pxVec3f(point), pxVec3f(glm::normalize(normal)), texcoord});
        }
        part.mesh.triangles.reserve(indices.count / 3);
        for (std::size_t i = 0; i < indices.count; i += 3) {
            Triangle3D face{ReadInteger(indices.bytes, i * indices.stride, indices.width),
                ReadInteger(indices.bytes, (i + 1) * indices.stride, indices.width),
                ReadInteger(indices.bytes, (i + 2) * indices.stride, indices.width)};
            if (orientation < 0.0) std::swap(face.b, face.c);
            part.mesh.triangles.push_back(face);
        }
        Require(part.mesh.IsValid(), "The GLB contains an invalid mesh or triangle index");
        model_.parts.push_back(std::move(part));
    }

    const Json& json_;
    Bytes buffer_;
    StaticModel3D model_;
    std::vector<bool> visited_;
    std::map<std::size_t, std::size_t> imageSlots_;
};

} // namespace

std::optional<StaticModel3D> DecodeStaticGlb(Bytes bytes, std::string& error) {
    try {
        Require(bytes.size() >= 20 && bytes.size() <= kMaxAssetBytes && ReadInteger(bytes, 0) == kMagic &&
                ReadInteger(bytes, 4) == 2 && ReadInteger(bytes, 8) == bytes.size(), "Invalid GLB 2.0 header or length");
        const auto jsonLength = ReadInteger(bytes, 12);
        Require(ReadInteger(bytes, 16) == kJson && jsonLength % 4 == 0, "Invalid GLB JSON chunk");
        const auto json = Slice(bytes, 20, jsonLength);
        const auto binaryOffset = std::size_t{20} + jsonLength;
        const auto binaryLength = ReadInteger(bytes, binaryOffset);
        Require(ReadInteger(bytes, binaryOffset + 4) == kBinary && binaryLength % 4 == 0, "Invalid GLB BIN chunk");
        const auto binary = Slice(bytes, binaryOffset + 8, binaryLength);
        auto root = Json::parse(json.begin(), json.end());
        auto model = GltfReader(root, binary).Read();
        error.clear();
        return model;
    } catch (const std::exception& failure) {
        error = failure.what();
        return std::nullopt;
    }
}

std::optional<StaticModel3D> LoadStaticGlb(const std::filesystem::path& path, std::string& error) {
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const std::streamoff length = file.tellg();
    if (length < 0 || length > static_cast<std::streamoff>(kMaxAssetBytes)) {
        error = "Cannot open the GLB file or it exceeds the import size limit";
        return std::nullopt;
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    file.seekg(0);
    if (!file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(length))) {
        error = "Cannot read the GLB file";
        return std::nullopt;
    }
    return DecodeStaticGlb(bytes, error);
}

} // namespace pixie

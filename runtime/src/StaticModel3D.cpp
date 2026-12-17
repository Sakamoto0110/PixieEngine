#include "pixie/runtime/ModelAsset3D.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <set>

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

    ModelAsset3D Read() {
        Require(json_.at("asset").at("version") == "2.0", "The GLB asset must use glTF 2.0");
        for (const auto& extension : json_.value("extensionsRequired", Json::array()))
            Require(extension == "EXT_texture_webp", "The GLB requires an unsupported extension");
        const auto& buffers = json_.at("buffers");
        Require(buffers.size() == 1 && !buffers.at(0).contains("uri"), "The GLB must contain one embedded buffer");
        buffer_ = Slice(buffer_, 0, Number(buffers.at(0), "byteLength"));
        model_.materials.emplace_back();
        for (const auto& material : json_.value("materials", Json::array())) AddMaterial(material);

        const auto& scene = json_.at("scenes").at(json_.contains("scene") ? Number(json_, "scene") : 0);
        const auto& nodes = json_.at("nodes");
        visited_.resize(nodes.size());
        const auto& roots = scene.at("nodes");
        for (const auto& root : roots) ReadNode(Index(root), std::nullopt, 0);
        Require(!model_.meshes.empty(), "The GLB scene has no supported triangle geometry");
        ReadAssembly();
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
        ModelMaterial3D result;
        result.name = material.value("name", std::string{});
        auto& surface = result.surface;
        const auto pbr = material.value("pbrMetallicRoughness", Json::object());
        const auto color = pbr.value("baseColorFactor", std::array<float, 4>{1, 1, 1, 1});
        if (material.contains("emissiveFactor")) {
            const auto& factor = material.at("emissiveFactor");
            Require(factor.is_array() && factor.size() == 3, "GLB emissiveFactor requires three color channels");
        }
        const auto emission = material.value("emissiveFactor", std::array<float, 3>{0, 0, 0});
        surface.baseColor = {color[0], color[1], color[2], color[3]};
        surface.emissive = {emission[0], emission[1], emission[2]};
        surface.metallic = pbr.value("metallicFactor", 1.0f);
        surface.roughness = pbr.value("roughnessFactor", 1.0f);
        surface.doubleSided = material.value("doubleSided", false);
        surface.alphaCutoff = material.value("alphaCutoff", 0.5f);
        const auto unitRange = [](float value) { return value >= 0.0f && value <= 1.0f; };
        Require(std::ranges::all_of(color, unitRange) && std::ranges::all_of(emission, unitRange) &&
                unitRange(surface.metallic) &&
                unitRange(surface.roughness) && unitRange(surface.alphaCutoff),
                "GLB material factors must be between zero and one");
        const auto alpha = material.value("alphaMode", std::string("OPAQUE"));
        Require(alpha == "OPAQUE" || alpha == "MASK" || alpha == "BLEND", "Invalid GLB alpha mode");
        if (alpha == "MASK") surface.alpha = MaterialAlpha3D::Mask;
        if (alpha == "BLEND") surface.alpha = MaterialAlpha3D::Blend;
        result.baseColor = ReadTexture(pbr, "baseColorTexture");
        result.metallicRoughness = ReadTexture(pbr, "metallicRoughnessTexture");
        result.normal = ReadTexture(material, "normalTexture");
        result.occlusion = ReadTexture(material, "occlusionTexture");
        if (result.normal) result.normalScale = material["normalTexture"].value("scale", 1.0f);
        if (result.occlusion) result.occlusionStrength = material["occlusionTexture"].value("strength", 1.0f);
        Require(std::isfinite(result.normalScale) && unitRange(result.occlusionStrength),
                "Invalid GLB normal scale or occlusion strength");
        surface.albedoSrgb = result.baseColor.has_value();
        surface.albedoPremultiplied = false;
        model_.materials.push_back(std::move(result));
    }

    std::optional<std::size_t> ReadTexture(const Json& owner, const char* key) {
        if (!owner.contains(key)) return {};
        const auto& info = owner.at(key);
        Require(info.value("texCoord", 0) == 0 && !info.contains("extensions"),
                "GLB material textures require untransformed TEXCOORD_0");
        const auto index = Number(info, "index");
        if (const auto existing = textureSlots_.find(index); existing != textureSlots_.end())
            return existing->second;
        const auto& texture = json_.at("textures").at(index);
        const auto webp = texture.value("extensions", Json::object()).value("EXT_texture_webp", Json::object());
        const auto source = webp.contains("source") ? Number(webp, "source") : Number(texture, "source");
        auto [imageSlot, newImage] = imageSlots_.try_emplace(source, model_.images.size());
        if (newImage) {
            const auto& image = json_.at("images").at(source);
            const auto mime = image.value("mimeType", std::string{});
            Require(!image.contains("uri") && (mime == "image/png" || mime == "image/jpeg" || mime == "image/webp"),
                    "GLB images must be embedded PNG, JPEG or WebP");
            std::string error;
            const auto bytes = ViewBytes(View(Number(image, "bufferView")));
            auto decoded = mime == "image/png" ? DecodePngStraight(bytes, error) :
                           mime == "image/jpeg" ? DecodeJpeg(bytes, error) : DecodeWebp(bytes, error);
            if (!decoded) throw std::runtime_error("GLB image: " + error);
            model_.images.push_back(std::move(*decoded));
        }
        ModelTexture3D result;
        result.image = imageSlot->second;
        if (texture.contains("sampler")) {
            const auto& sampler = json_.at("samplers").at(Number(texture, "sampler"));
            result.magFilter = sampler.value("magFilter", result.magFilter);
            result.minFilter = sampler.value("minFilter", result.minFilter);
            result.wrapS = sampler.value("wrapS", result.wrapS);
            result.wrapT = sampler.value("wrapT", result.wrapT);
            const auto wrap = [](int mode) { return mode == 10497 || mode == 33071 || mode == 33648; };
            Require((result.magFilter == 9728 || result.magFilter == 9729) &&
                    (result.minFilter == 9728 || result.minFilter == 9729 ||
                     (result.minFilter >= 9984 && result.minFilter <= 9987)) &&
                    wrap(result.wrapS) && wrap(result.wrapT), "Invalid GLB sampler settings");
        }
        const auto output = model_.textures.size();
        model_.textures.push_back(result);
        textureSlots_.emplace(index, output);
        return output;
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

    void ReadNode(std::size_t index, std::optional<std::size_t> parent, std::size_t depth) {
        Require(depth < 256 && !visited_.at(index), "The GLB scene contains a repeated node or is nested too deeply");
        visited_[index] = true;
        const auto& node = json_.at("nodes").at(index);
        Require(!node.contains("skin"), "Skinned GLB nodes are unsupported");
        ModelNode3D result;
        result.name = node.value("name", std::string{});
        result.local = NodeMatrix(node);
        result.parent = parent;
        const auto det = glm::determinant(glm::dmat3(result.local));
        Require(std::isfinite(det) && det != 0 && IsFinite3D(pxVec3(result.local[3])),
                "Invalid GLB node transform");
        if (node.contains("extras")) result.extras = node.at("extras").dump();
        if (node.contains("mesh")) {
            const auto source = Number(node, "mesh");
            const auto [slot, inserted] = meshSlots_.try_emplace(source, model_.meshes.size());
            result.mesh = slot->second;
            if (inserted) {
                auto& parts = model_.meshes.emplace_back();
                for (const auto& primitive : json_.at("meshes").at(source).at("primitives"))
                    parts.push_back(ReadPrimitive(primitive));
                Require(!parts.empty(), "GLB mesh has no primitives");
            }
        }
        const auto output = model_.nodes.size();
        model_.nodes.push_back(std::move(result));
        metadata_.push_back(node.value("extras", Json::object()));
        for (const auto& child : node.value("children", Json::array())) ReadNode(Index(child), output, depth + 1);
    }

    ModelPrimitive3D ReadPrimitive(const Json& primitive) {
        Require(primitive.value("mode", 4) == 4 && !primitive.contains("targets"),
                "The GLB importer requires static triangle primitives");
        const auto& attrs = primitive.at("attributes");
        const auto positions = ReadAccessor(Number(attrs, "POSITION"), "VEC3", 3);
        const auto normals = ReadAccessor(Number(attrs, "NORMAL"), "VEC3", 3);
        const auto indices = ReadAccessor(Number(primitive, "indices"), "SCALAR", 1);
        std::optional<Accessor> uv;
        if (attrs.contains("TEXCOORD_0")) uv = ReadAccessor(Number(attrs, "TEXCOORD_0"), "VEC2", 2);
        std::optional<Accessor> tangent;
        if (attrs.contains("TANGENT")) tangent = ReadAccessor(Number(attrs, "TANGENT"), "VEC4", 4);
        std::size_t material = 0;
        if (primitive.contains("material")) {
            const auto index = Number(primitive, "material");
            Require(index < model_.materials.size() - 1, "Invalid GLB material index");
            material = index + 1;
        }
        const auto& surface = model_.materials.at(material);
        Require(positions.count == normals.count && (!uv || uv->count == positions.count) &&
                (!tangent || tangent->count == positions.count) &&
                (uv || !(surface.baseColor || surface.normal || surface.metallicRoughness || surface.occlusion)) &&
                indices.count % 3 == 0,
                "GLB attribute and index counts are inconsistent, or a textured primitive has no UVs");

        ModelPrimitive3D part;
        part.material = material;
        part.mesh.vertices.reserve(positions.count);
        for (std::size_t i = 0; i < positions.count; ++i) {
            const auto point = pxVec3f(positions.Float(i, 0), positions.Float(i, 1), positions.Float(i, 2));
            const auto normal = pxVec3f(normals.Float(i, 0), normals.Float(i, 1), normals.Float(i, 2));
            const pxVec2f texcoord = uv ? pxVec2f(uv->Float(i, 0), uv->Float(i, 1)) : pxVec2f(0.0f);
            part.mesh.vertices.push_back({point, normal, texcoord});
            if (tangent) {
                const pxVec4f value(tangent->Float(i, 0), tangent->Float(i, 1), tangent->Float(i, 2), tangent->Float(i, 3));
                Require(IsFinite3D(pxVec3(value)) && std::abs(value.w) == 1.0f, "Invalid GLB tangent");
                part.tangents.push_back(value);
            }
        }
        part.mesh.triangles.reserve(indices.count / 3);
        for (std::size_t i = 0; i < indices.count; i += 3) {
            Triangle3D face{ReadInteger(indices.bytes, i * indices.stride, indices.width),
                ReadInteger(indices.bytes, (i + 1) * indices.stride, indices.width),
                ReadInteger(indices.bytes, (i + 2) * indices.stride, indices.width)};
            part.mesh.triangles.push_back(face);
        }
        Require(part.mesh.IsValid(), "The GLB contains an invalid mesh or triangle index");
        return part;
    }

    static ButtonShape3D Shape(const Json& extras) {
        const auto name = extras.at("button_shape").get<std::string>();
        if (name == "round") return ButtonShape3D::Round;
        if (name == "square") return ButtonShape3D::Square;
        Require(name == "rect", "Unsupported GLB button_shape");
        return ButtonShape3D::Rect;
    }

    void ReadAssembly() {
        std::map<std::size_t, std::size_t> sockets;
        std::set<std::string> ids;
        std::optional<std::size_t> buttonBase;
        for (std::size_t i = 0; i < model_.nodes.size(); ++i) {
            const auto& extras = metadata_[i];
            if (!extras.is_object()) continue;
            const auto& node = model_.nodes[i];
            if (extras.value("pixie_role", std::string{}) == "socket") {
                auto id = extras.at("pixie_id").get<std::string>();
                Require(!id.empty() && ids.insert(id).second, "Empty or duplicate GLB socket ID");
                sockets.emplace(i, model_.sockets.size());
                model_.sockets.push_back({std::move(id), Shape(extras), i, {}, {}});
            } else if (!node.parent && node.name == "Base" && extras.contains("button_shape")) {
                Require(!buttonBase, "A standalone GLB button requires a single Base root");
                buttonBase = i;
            }
            if (!node.parent || !sockets.contains(*node.parent)) continue;
            auto& socket = model_.sockets[sockets.at(*node.parent)];
            if (node.name == "Outline") {
                Require(!socket.outline, "Duplicate Outline within a GLB socket");
                socket.outline = i;
            }
            if (extras.value("pixie_role", std::string{}) == "button_preview") {
                Require(!socket.preview && Shape(extras) == socket.shape, "Invalid preview within a GLB socket");
                socket.preview = i;
            }
        }
        if (!buttonBase) return;
        Require(std::ranges::count_if(model_.nodes, [](const auto& node) { return !node.parent; }) == 1,
                "A standalone GLB button requires a single Base root");
        const auto shape = Shape(metadata_[*buttonBase]);
        for (std::size_t i = *buttonBase + 1; i < model_.nodes.size(); ++i) {
            if (model_.nodes[i].parent != buttonBase || model_.nodes[i].name != "Cap") continue;
            Require(!model_.button && metadata_[i].is_object(), "Invalid GLB Cap node");
            const auto travel = metadata_[i].at("press_travel_m").get<double>();
            Require(std::isfinite(travel) && travel > 0, "Invalid GLB button press travel");
            model_.button = ModelButton3D{shape, *buttonBase, i, travel};
        }
        Require(model_.button.has_value(), "GLB button requires a Cap child");
    }

    const Json& json_;
    Bytes buffer_;
    ModelAsset3D model_;
    std::vector<bool> visited_;
    std::vector<Json> metadata_;
    std::map<std::size_t, std::size_t> imageSlots_, textureSlots_, meshSlots_;
};

} // namespace

std::optional<ModelAsset3D> DecodeModelGlb(Bytes bytes, std::string& error) {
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

std::optional<ModelAsset3D> LoadModelGlb(const std::filesystem::path& path, std::string& error) {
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
    return DecodeModelGlb(bytes, error);
}

namespace {

std::optional<StaticModel3D> Flatten(std::optional<ModelAsset3D> model, std::string& error) {
    if (!model) return {};
    StaticModel3D result;
    result.images = std::move(model->images);
    for (const auto& material : model->materials) {
        const auto image = material.baseColor ? std::optional{model->textures[*material.baseColor].image} : std::nullopt;
        result.materials.push_back({material.surface, image});
    }
    std::vector<pxMat4> transforms;
    for (const auto& node : model->nodes) {
        transforms.push_back(node.parent ? transforms[*node.parent] * node.local : node.local);
        if (!node.mesh) continue;
        const auto transform = transforms.back();
        const auto linear = glm::dmat3(transform);
        const auto normalMatrix = glm::transpose(glm::inverse(linear));
        for (const auto& primitive : model->meshes[*node.mesh]) {
            auto& part = result.parts.emplace_back(StaticModelPart3D{primitive.mesh, primitive.material});
            for (auto& vertex : part.mesh.vertices) {
                vertex.position = pxVec3f(transform * pxVec4(vertex.position, 1));
                vertex.normal = pxVec3f(glm::normalize(normalMatrix * pxVec3(vertex.normal)));
            }
            if (glm::determinant(linear) < 0)
                for (auto& face : part.mesh.triangles) std::swap(face.b, face.c);
            if (!part.mesh.IsValid()) {
                error = "Invalid GLB node transform";
                return {};
            }
        }
    }
    return result;
}

} // namespace

std::optional<StaticModel3D> DecodeStaticGlb(Bytes bytes, std::string& error) {
    return Flatten(DecodeModelGlb(bytes, error), error);
}

std::optional<StaticModel3D> LoadStaticGlb(const std::filesystem::path& path, std::string& error) {
    return Flatten(LoadModelGlb(path, error), error);
}

} // namespace pixie

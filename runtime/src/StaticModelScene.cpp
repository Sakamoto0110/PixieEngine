#include "StaticModelScene.hpp"
#include "IndirectLighting3D.hpp"

#include "pixie/core/Log.hpp"
#include "pixie/render/RenderTarget.hpp"
#include "pixie/render/3d/Camera3D.hpp"
#include "pixie/runtime/ProjectFile.hpp"
#include "pixie/runtime/Name.hpp"
#include "pixie/runtime/Scene.hpp"
#include "pixie/runtime/SceneProject.hpp"
#include "pixie/runtime/World.hpp"
#include "pixie/runtime/WorldView3D.hpp"

#include <nlohmann/json.hpp>
#include <stb_easy_font.h>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>

namespace pixie {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;

const pxVec3 kCameraBackward = glm::normalize(pxVec3(1.0, 0.7, 1.4));
const glm::dquat kCameraOrientation = glm::quatLookAtRH(-kCameraBackward, pxVec3(0, 1, 0));
constexpr pxVec3 kScreenUp(0, 1, 0);
constexpr pxVec3 kForward(0, 0, -1);

std::string_view ShapeName(ButtonShape3D shape) {
    switch (shape) {
        case ButtonShape3D::Round: return "round";
        case ButtonShape3D::Square: return "square";
        case ButtonShape3D::Rect: return "rect";
    }
    return {};
}

const std::string& ButtonPath(const StaticModelInstance3D& placement, ButtonShape3D shape) {
    if (shape == ButtonShape3D::Round) return placement.buttonRound;
    if (shape == ButtonShape3D::Square) return placement.buttonSquare;
    return placement.buttonRect;
}

Json Overrides(const StaticModelInstance3D& instance) {
    if (instance.slotOverrides.empty()) return Json::object();
    auto parsed = Json::parse(instance.slotOverrides, nullptr, false);
    return parsed.is_object() ? std::move(parsed) : Json::object();
}

struct SocketState {
    std::optional<bool> occupancy;
    bool outline = true;
    pxVec3f tint{1.0f};
    std::string label, action;

    explicit SocketState(const Json& entry) {
        if (!entry.is_object()) return;
        if (const auto field = entry.find("occupied"); field != entry.end() && field->is_boolean())
            occupancy = field->get<bool>();
        if (const auto field = entry.find("outlineVisible"); field != entry.end() && field->is_boolean())
            outline = field->get<bool>();
        if (const auto field = entry.find("tint"); field != entry.end() && field->is_array() && field->size() == 3 &&
            std::ranges::all_of(*field, [](const Json& channel) { return channel.is_number(); })) {
            for (int channel = 0; channel < 3; ++channel)
                tint[channel] = std::clamp((*field)[static_cast<std::size_t>(channel)].get<float>(), 0.0f, 1.0f);
        }
        if (const auto field = entry.find("label"); field != entry.end() && field->is_string())
            label = field->get<std::string>().substr(0, 48);
        if (const auto field = entry.find("action"); field != entry.end() && field->is_string())
            action = field->get<std::string>();
    }

    bool Occupied(const ModelSocket3D& socket) const { return occupancy.value_or(socket.preview.has_value()); }
};

SocketState State(const Json& overrides, std::string_view id) {
    const auto found = overrides.find(id);
    return SocketState(found == overrides.end() ? Json{} : *found);
}

std::array<double, 16> MatrixValues(const pxMat4& matrix) {
    std::array<double, 16> values{};
    for (int column = 0; column < 4; ++column)
        for (int row = 0; row < 4; ++row)
            values[static_cast<std::size_t>(column * 4 + row)] = matrix[column][row];
    return values;
}

struct Bounds {
    pxVec3 minimum{std::numeric_limits<double>::infinity()};
    pxVec3 maximum{-std::numeric_limits<double>::infinity()};

    void Include(pxVec3 point) {
        minimum = glm::min(minimum, point);
        maximum = glm::max(maximum, point);
    }

    void Include(const Bounds& bounds, const pxMat4& transform) {
        for (const double x : {bounds.minimum.x, bounds.maximum.x})
            for (const double y : {bounds.minimum.y, bounds.maximum.y})
                for (const double z : {bounds.minimum.z, bounds.maximum.z})
                    Include(pxVec3(transform * pxVec4(x, y, z, 1.0)));
    }
};

bool Visible(const StaticModelInstance3D& instance) {
    return instance.visible && !instance.model.empty();
}

Transform3D Pose(const StaticModelInstance3D& instance) {
    return {{instance.x, instance.y, instance.z},
            glm::dquat(glm::radians(pxVec3(instance.rotationX, instance.rotationY, instance.rotationZ))),
            {instance.scaleX, instance.scaleY, instance.scaleZ}};
}

GLsizei ViewportSampleCount() {
    bool supportsFour = true;
    bool supportsTwo = true;
    for (const GLenum format : {GL_RGBA8, GL_DEPTH_COMPONENT24}) {
        GLint count = 0;
        glGetInternalformativ(GL_RENDERBUFFER, format, GL_NUM_SAMPLE_COUNTS, 1, &count);
        if (count <= 0) return 0;
        std::vector<GLint> samples(static_cast<std::size_t>(count));
        glGetInternalformativ(GL_RENDERBUFFER, format, GL_SAMPLES, count, samples.data());
        supportsFour &= std::ranges::find(samples, 4) != samples.end();
        supportsTwo &= std::ranges::find(samples, 2) != samples.end();
    }
    if (supportsFour) return 4;
    return supportsTwo ? 2 : 0;
}

} // namespace

struct StaticModelScene::Model {
    struct Part {
        MeshBuffer3D mesh;
        std::shared_ptr<const Mesh3D> geometry;
        std::size_t material = 0;
    };

    struct Material {
        std::string name;
        VisualMaterial3D surface;
        MeshSurfaceMaps3D maps;
        pxVec3f diffuse;
    };

    std::vector<Texture> textures;
    std::vector<Material> materials;
    std::vector<std::vector<Part>> meshes;
    std::vector<ModelNode3D> nodes;
    std::vector<pxMat4> frames;
    std::vector<ModelSocket3D> sockets;
    std::optional<ModelButton3D> button;
    Bounds bounds;

    ~Model() {
        for (auto& mesh : meshes)
            for (auto& part : mesh) part.mesh.Destroy();
        for (auto& texture : textures) texture.Destroy();
    }

    static std::unique_ptr<Model> Load(const fs::path& path, std::string& error) {
        auto decoded = LoadModelGlb(path, error);
        if (!decoded) return {};

        GLint maxSize = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxSize);
        auto model = std::make_unique<Model>();
        model->textures.resize(decoded->textures.size());
        for (std::size_t index = 0; index < model->textures.size(); ++index) {
            const auto& source = decoded->textures[index];
            const auto& image = decoded->images[source.image];
            auto& texture = model->textures[index];
            if (image.width > maxSize || image.height > maxSize || !texture.Create(image) ||
                glGetError() != GL_NO_ERROR) {
                error = "Cannot upload a GLB material texture. Check the texture size.";
                return {};
            }
            glTextureParameteri(texture.Id(), GL_TEXTURE_MAG_FILTER, source.magFilter);
            glTextureParameteri(texture.Id(), GL_TEXTURE_MIN_FILTER, source.minFilter);
            glTextureParameteri(texture.Id(), GL_TEXTURE_WRAP_S, source.wrapS);
            glTextureParameteri(texture.Id(), GL_TEXTURE_WRAP_T, source.wrapT);
        }
        const auto texture = [&](std::optional<std::size_t> index) {
            return index ? &model->textures[*index] : nullptr;
        };
        for (const auto& material : decoded->materials) {
            auto surface = material.surface;
            surface.albedo = texture(material.baseColor);
            pxVec3f diffuse(surface.baseColor);
            if (material.baseColor) {
                const auto& image = decoded->images[decoded->textures[*material.baseColor].image];
                pxVec3f sum(0.0f);
                std::size_t count = 0;
                const auto stride = std::max<std::size_t>(1, image.pixels.size() / (4 * 1024));
                for (std::size_t i = 0; i + 3 < image.pixels.size(); i += stride * 4) {
                    pxVec3f color{image.pixels[i], image.pixels[i + 1], image.pixels[i + 2]};
                    color /= 255.0f;
                    if (surface.albedoSrgb) {
                        for (int channel = 0; channel < 3; ++channel) {
                            const auto value = color[channel];
                            color[channel] = value <= 0.04045f ? value / 12.92f :
                                std::pow((value + 0.055f) / 1.055f, 2.4f);
                        }
                    }
                    sum += color;
                    ++count;
                }
                if (count) diffuse *= sum / float(count);
            }
            model->materials.push_back({material.name, surface,
                {texture(material.normal), texture(material.metallicRoughness), texture(material.occlusion),
                 material.normalScale, material.occlusionStrength}, diffuse * (1.0f - surface.metallic)});
        }
        std::vector<Bounds> meshBounds(decoded->meshes.size());
        model->meshes.resize(decoded->meshes.size());
        for (std::size_t mesh = 0; mesh < decoded->meshes.size(); ++mesh) {
            model->meshes[mesh] = std::vector<Part>(decoded->meshes[mesh].size());
            for (std::size_t primitive = 0; primitive < decoded->meshes[mesh].size(); ++primitive) {
                auto& source = decoded->meshes[mesh][primitive];
                auto& part = model->meshes[mesh][primitive];
                if (!part.mesh.Create(source.mesh, source.tangents) || glGetError() != GL_NO_ERROR) {
                    error = "Cannot upload the GLB mesh.";
                    return {};
                }
                part.material = source.material;
                for (const auto& vertex : source.mesh.vertices) meshBounds[mesh].Include(pxVec3(vertex.position));
                part.geometry = std::make_shared<Mesh3D>(std::move(source.mesh));
            }
        }
        model->nodes = std::move(decoded->nodes);
        model->sockets = std::move(decoded->sockets);
        model->button = decoded->button;
        for (const auto& node : model->nodes) {
            model->frames.push_back(node.parent ? model->frames[*node.parent] * node.local : node.local);
            if (node.mesh) model->bounds.Include(meshBounds[*node.mesh], model->frames.back());
        }
        return model;
    }

    const ModelSocket3D* FindSocket(std::string_view id) const {
        const auto found = std::ranges::find(sockets, id, &ModelSocket3D::id);
        return found == sockets.end() ? nullptr : &*found;
    }

    void DrawNode(std::vector<MeshPlacement3D>& draws, std::size_t index, const pxMat4& matrix,
                  pxVec3f tint = pxVec3f(1.0f), const Texture* label = nullptr,
                  std::vector<GISurface3D>* geometry = nullptr) const {
        if (!nodes[index].mesh) return;
        for (const auto& part : meshes[*nodes[index].mesh]) {
            const auto& material = materials[part.material];
            MeshPlacement3D placement{.mesh = &part.mesh, .matrix = matrix, .material = &material.surface,
                                      .maps = material.maps};
            if (material.name == "Button_CapTop" || material.name == "Button_CapSide") placement.tint = tint;
            if (material.name == "Button_CapTop") placement.label = label;
            draws.push_back(placement);
            if (geometry && material.surface.alpha != MaterialAlpha3D::Blend)
                geometry->push_back({part.geometry, pxMat4f(matrix), material.diffuse * placement.tint});
        }
    }

    void DrawButton(std::vector<MeshPlacement3D>& draws, const pxMat4& socket, const SocketState& state,
                    double press, const Texture* label, std::vector<GISurface3D>* geometry = nullptr) const {
        std::vector<pxMat4> framesInWorld;
        framesInWorld.reserve(nodes.size());
        for (std::size_t index = 0; index < nodes.size(); ++index) {
            const auto& node = nodes[index];
            auto local = node.local;
            if (index == button->cap)
                local[3] -= local[1] * (press * button->pressTravelMeters);
            framesInWorld.push_back((node.parent ? framesInWorld[*node.parent] : socket) * local);
            DrawNode(draws, index, framesInWorld.back(), state.tint, label, geometry);
        }
    }
};

StaticModelScene::StaticModelScene() : editorOrientation_(kCameraOrientation) {}
StaticModelScene::~StaticModelScene() { Reset(); }

void StaticModelScene::SetFolder(const fs::path& folder) {
    references_.clear();
    models_.clear();
    ClearPresses();
    FrameOnNextDraw(true);
    FrameOnNextDraw(false);
    folder_ = folder;
}

void StaticModelScene::Reset() {
    indirect_.reset();
    references_.clear();
    models_.clear();
    ClearPresses();
    FrameOnNextDraw(true);
    FrameOnNextDraw(false);
    for (auto& [key, label] : labels_) label.texture.Destroy();
    labels_.clear();
    renderer_.Destroy();
    ReleaseMultisampledViewport();
    multisampledSize_ = {};
    viewportSamples_.reset();
    rendererAttempted_ = rendererReady_ = false;
}

bool StaticModelScene::BindMultisampledViewport(FramebufferSize size) {
    if (!viewportSamples_) viewportSamples_ = ViewportSampleCount();
    if (*viewportSamples_ == 0) return false;

    if (size.width != multisampledSize_.width || size.height != multisampledSize_.height) {
        ReleaseMultisampledViewport();
        multisampledSize_ = size;
        const auto makeAttachment = [&](GLenum format, GLenum attachment, GLuint& buffer) {
            glCreateRenderbuffers(1, &buffer);
            glNamedRenderbufferStorageMultisample(buffer, *viewportSamples_, format, size.width, size.height);
            glNamedFramebufferRenderbuffer(multisampledFramebuffer_, attachment, GL_RENDERBUFFER, buffer);
        };
        glCreateFramebuffers(1, &multisampledFramebuffer_);
        makeAttachment(GL_RGBA8, GL_COLOR_ATTACHMENT0, multisampledColor_);
        makeAttachment(GL_DEPTH_COMPONENT24, GL_DEPTH_ATTACHMENT, multisampledDepth_);
        if (glCheckNamedFramebufferStatus(multisampledFramebuffer_, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
            ReleaseMultisampledViewport();
            LogWarning("3D viewport: multisampled framebuffer unavailable for this size");
        }
    }
    if (multisampledFramebuffer_ == 0) return false;
    glBindFramebuffer(GL_FRAMEBUFFER, multisampledFramebuffer_);
    SetViewport(size);
    return true;
}

void StaticModelScene::ResolveMultisampledViewport(const RenderTarget& target) const {
    // The editor reads a regular texture, and native viewport callers may read its depth.
    const auto [width, height] = target.Size();
    glBlitNamedFramebuffer(multisampledFramebuffer_, target.Framebuffer(), 0, 0, width, height,
                           0, 0, width, height, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
}

void StaticModelScene::ReleaseMultisampledViewport() {
    if (multisampledFramebuffer_) glDeleteFramebuffers(1, &multisampledFramebuffer_);
    const std::array attachments{multisampledColor_, multisampledDepth_};
    if (multisampledColor_ || multisampledDepth_)
        glDeleteRenderbuffers(static_cast<GLsizei>(attachments.size()), attachments.data());
    multisampledFramebuffer_ = multisampledColor_ = multisampledDepth_ = 0;
}

void StaticModelScene::ClearPresses() { presses_.clear(); }

void StaticModelScene::FrameOnNextDraw(bool editing) {
    if (!editing) indirect_.reset();
    (editing ? editFrame_ : playFrame_).reset();
    if (editing) {
        editorNavigation_ = {};
        editorTranslation_ = pxVec3(0);
        editorOrientation_ = kCameraOrientation;
    }
}

void StaticModelScene::Navigate(FramebufferSize size, const Input& input, double seconds) {
    editorNavigation_.SetViewport(size);
    PanAndZoom(editorNavigation_, input);

    // Collect movement only while steering, including a complete drag between updates.
    auto steering = input.IsDown(MouseButton::Right);
    pxVec2 look(0.0);
    const auto events = input.Events();
    for (auto event = events.rbegin(); event != events.rend(); ++event) {
        if (const auto* button = std::get_if<MouseButtonEvent>(&*event);
            button && button->button == MouseButton::Right) {
            steering = button->Released();
        } else if (steering) {
            if (const auto* move = std::get_if<MouseMoveEvent>(&*event)) look += move->delta;
        }
    }
    if (look.x != 0 || look.y != 0) {
        constexpr double radiansPerPixel = 0.005;
        const auto yaw = glm::angleAxis(-look.x * radiansPerPixel, kScreenUp);
        const auto pitch = glm::angleAxis(-look.y * radiansPerPixel, pxVec3(1, 0, 0));
        editorOrientation_ = glm::normalize(editorOrientation_ * yaw * pitch);
    }
    if (!input.IsDown(MouseButton::Right) || !std::isfinite(seconds) || seconds <= 0.0) return;

    const auto axis = [&](Key positive, Key negative) { return double(input.IsDown(positive)) - input.IsDown(negative); };
    const double delta = std::min(seconds, 0.1);
    const double roll = axis(Key::C, Key::Z);
    if (roll != 0.0)
        editorOrientation_ = glm::normalize(editorOrientation_ * glm::angleAxis(roll * delta, kForward));
    const pxVec3 movement(axis(Key::D, Key::A), axis(Key::E, Key::Q), axis(Key::S, Key::W));
    const double magnitude = glm::length(movement);
    if (magnitude == 0.0) return;
    const double reference = editFrame_ ? editFrame_->radius : 1.0;
    const double speed = (input.IsDown(Key::LeftShift) || input.IsDown(Key::RightShift)) ? 4.0 : 1.0;
    editorTranslation_ += (editorOrientation_ * movement) * (reference * speed * delta / magnitude);
}

fs::path StaticModelScene::Resolve(std::string_view reference, std::string& error) const {
    if (folder_.empty() || !IsProjectAssetPath(reference, ".glb")) {
        error = "Expected a project-relative .glb path.";
        return {};
    }
    const fs::path relative(std::u8string(reinterpret_cast<const char8_t*>(reference.data()), reference.size()));
    std::error_code status;
    const auto root = fs::canonical(folder_, status);
    if (!status) {
        const auto target = fs::weakly_canonical(root / relative, status);
        const auto inside = target.lexically_relative(root);
        if (!status && !inside.empty() && *inside.begin() != "..") return target;
    }
    error = "Cannot resolve the model file inside the project.";
    return {};
}

StaticModelScene::Model* StaticModelScene::Get(std::string_view reference) {
    auto found = references_.find(reference);
    std::string error;
    if (found == references_.end()) {
        auto path = Resolve(reference, error);
        found = references_.emplace(reference, std::move(path)).first;
        if (!error.empty()) LogWarning(std::format("GLB {}: {}", reference, error));
    }
    if (found->second.empty()) return nullptr;
    auto [slot, inserted] = models_.try_emplace(found->second);
    if (inserted) {
        slot->second = Model::Load(slot->first, error);
        if (!slot->second) LogWarning(std::format("GLB {}: {}", reference, error));
    }
    return slot->second.get();
}

const StaticModelScene::Model* StaticModelScene::Button(const StaticModelInstance3D& instance,
                                                      ButtonShape3D shape, std::string& error) {
    const auto& path = ButtonPath(instance, shape);
    if (path.empty()) {
        error = std::format("Assign a {} button GLB in the model's Inspector.", ShapeName(shape));
        return nullptr;
    }
    const auto* button = Get(path);
    if (!button || !button->button || button->button->shape != shape) {
        error = std::format("'{}' must be a valid {} button GLB.", path, ShapeName(shape));
        return nullptr;
    }
    return button;
}

const Texture* StaticModelScene::Label(ButtonShape3D shape, const std::string& text) {
    if (text.empty()) return nullptr;
    auto [found, inserted] = labels_.try_emplace({shape, text});
    auto& label = found->second;
    label.used = true;
    if (inserted) {
        std::string printable = text;
        for (auto& character : printable)
            if (character < ' ' || character > '~') character = '?';
        struct FontVertex { float x, y, z; std::uint32_t color; };
        std::vector<FontVertex> vertices(printable.size() * 20 * 4);
        const int quads = stb_easy_font_print(0, 0, printable.data(), nullptr, vertices.data(),
                                             static_cast<int>(vertices.size() * sizeof(FontVertex)));
        if (quads == 0) return nullptr;
        const int width = shape == ButtonShape3D::Rect ? 384 : 128;
        constexpr int height = 128;
        float left = vertices[0].x, right = left, top = vertices[0].y, bottom = top;
        for (int vertex = 0; vertex < quads * 4; ++vertex) {
            const auto& point = vertices[static_cast<std::size_t>(vertex)];
            left = std::min(left, point.x);
            right = std::max(right, point.x);
            top = std::min(top, point.y);
            bottom = std::max(bottom, point.y);
        }
        const float margin = shape == ButtonShape3D::Round ? 0.60f : 0.78f;
        const float scale = std::min(static_cast<float>(width) * margin / (right - left),
                                     static_cast<float>(height) * 0.38f / (bottom - top));
        Image image{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height * 4, 0)};
        const auto x = [&](float position) { return (position - (left + right) * 0.5f) * scale + width * 0.5f; };
        const auto y = [&](float position) { return (position - (top + bottom) * 0.5f) * scale + height * 0.5f; };
        for (int quad = 0; quad < quads; ++quad) {
            const auto offset = static_cast<std::size_t>(quad) * 4;
            for (int row = static_cast<int>(y(vertices[offset].y)); row < y(vertices[offset + 2].y); ++row)
                for (int column = static_cast<int>(x(vertices[offset].x)); column < x(vertices[offset + 2].x); ++column)
                    image.pixels[(static_cast<std::size_t>(row) * width + column) * 4 + 3] = 255;
        }
        if (!label.texture.Create(image)) return nullptr;
        glTextureParameteri(label.texture.Id(), GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTextureParameteri(label.texture.Id(), GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }
    return label.texture.IsValid() ? &label.texture : nullptr;
}

double StaticModelScene::PressDepth(entt::entity entity, std::string_view socket) {
    const auto found = presses_.find({entity, std::string(socket)});
    if (found == presses_.end()) return 0.0;
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - found->second).count();
    if (elapsed >= 0.42) {
        presses_.erase(found);
        return 0.0;
    }
    return std::clamp(std::min(elapsed / 0.08, (0.42 - elapsed) / 0.13), 0.0, 1.0);
}

std::string StaticModelScene::Inspect(const World& world, entt::entity entity, std::string_view requested,
                                      std::string& error) {
    const auto& registry = world.Registry();
    const auto* instance = registry.valid(entity) ? registry.try_get<StaticModelInstance3D>(entity) : nullptr;
    if (!instance || instance->model.empty()) {
        error = "Select a placement with a static model assigned.";
        return {};
    }
    const auto* model = Get(instance->model);
    if (!model) {
        error = std::format("Cannot load the static model '{}'.", instance->model);
        return {};
    }
    if (!requested.empty() && !model->FindSocket(requested)) {
        error = std::format("The model has no socket '{}'.", requested);
        return {};
    }
    const auto overrides = Overrides(*instance);
    const auto matrix = Pose(*instance).Matrix();
    Json sockets = Json::array();
    for (const auto& socket : model->sockets) {
        if (!requested.empty() && socket.id != requested) continue;
        const auto state = State(overrides, socket.id);
        const auto occupied = state.Occupied(socket);
        const auto socketWorld = matrix * model->frames[socket.node];
        std::string problem;
        const auto* button = Button(*instance, socket.shape, problem);
        Json entry{{"id", socket.id}, {"shape", ShapeName(socket.shape)}, {"node", socket.node},
                   {"defaultOccupied", socket.preview.has_value()}, {"occupied", occupied},
                   {"overridden", overrides.contains(socket.id)},
                   {"occupancy", !state.occupancy ? "default" : occupied ? "installed" : "empty"},
                   {"outlineVisible", state.outline && socket.outline.has_value()},
                   {"buttonAsset", ButtonPath(*instance, socket.shape)}, {"canInstall", button != nullptr},
                   {"problem", problem}, {"tint", {state.tint.r, state.tint.g, state.tint.b}},
                   {"label", state.label}, {"action", state.action},
                   {"local", MatrixValues(model->nodes[socket.node].local)}, {"world", MatrixValues(socketWorld)}};
        if (occupied && button) {
            const auto cap = button->button->cap;
            auto capLocal = button->nodes[cap].local;
            const double travel = button->button->pressTravelMeters;
            const double depth = PressDepth(entity, socket.id) * travel;
            capLocal[3] -= capLocal[1] * depth;
            const auto baseWorld = socketWorld * button->frames[button->button->base];
            entry["pressTravelMeters"] = travel;
            entry["pressDepthMeters"] = depth;
            entry["baseWorld"] = MatrixValues(baseWorld);
            entry["capWorld"] = MatrixValues(baseWorld * capLocal);
        }
        sockets.push_back(std::move(entry));
    }
    Json nodes = Json::array();
    if (requested.empty()) {
        for (const auto& node : model->nodes) {
            nodes.push_back({{"name", node.name}, {"parent", node.parent ? Json(*node.parent) : Json{}},
                             {"local", MatrixValues(node.local)}, {"mesh", node.mesh ? Json(*node.mesh) : Json{}},
                             {"extras", node.extras.empty() ? Json{} : Json::parse(node.extras)}});
        }
    }
    Json result{{"model", instance->model}, {"sockets", std::move(sockets)}, {"nodes", std::move(nodes)}};
    if (const auto* id = registry.try_get<SceneId>(entity))
        result["sceneId"] = std::format("{:016x}", id->value);
    return result.dump();
}

bool StaticModelScene::Edit(const StaticModelInstance3D& instance, entt::entity entity, std::string_view text,
                            bool editing, std::string& replacement, std::string& error) {
    const auto request = Json::parse(text, nullptr, false);
    if (!request.is_object() || !request.contains("socket") || !request["socket"].is_string() ||
        !request.contains("operation") || !request["operation"].is_string()) {
        error = "Provide a socket ID and a button operation.";
        return false;
    }
    const auto id = request["socket"].get<std::string>();
    const auto operation = request["operation"].get<std::string>();
    const auto* model = Get(instance.model);
    const auto* socket = model ? model->FindSocket(id) : nullptr;
    if (!socket) {
        error = std::format("The model has no socket '{}'.", id);
        return false;
    }
    auto overrides = Overrides(instance);
    const auto state = State(overrides, id);
    if (operation == "press") {
        if (!state.Occupied(*socket)) {
            error = "Install a button before pressing this socket.";
            return false;
        }
        if (!Button(instance, socket->shape, error)) return false;
        presses_.insert_or_assign({entity, id}, std::chrono::steady_clock::now());
        return true;
    }
    if (!editing) {
        error = "Change the assembly in Edit mode.";
        return false;
    }
    if (operation == "reset") {
        overrides.erase(id);
        replacement = overrides.empty() ? std::string{} : overrides.dump();
        return true;
    }
    auto& entry = overrides[id];
    if (!entry.is_object()) entry = Json::object();
    if (operation == "install") {
        if (!Button(instance, socket->shape, error)) return false;
        entry["occupied"] = true;
    } else if (operation == "remove") {
        entry["occupied"] = false;
    } else if (operation == "inherit") {
        entry.erase("occupied");
    } else if (operation == "outline" && request.contains("visible") && request["visible"].is_boolean()) {
        entry["outlineVisible"] = request["visible"];
    } else if (operation == "appearance") {
        if (!state.Occupied(*socket) || !Button(instance, socket->shape, error)) {
            if (error.empty()) error = "Install a button before changing its appearance.";
            return false;
        }
        const auto tint = request.find("tint");
        const auto label = request.find("label");
        const auto action = request.find("action");
        const auto validText = [&](const auto& field, std::size_t maximum, bool ascii) {
            if (field == request.end() || !field->is_string()) return false;
            const auto& value = field->template get_ref<const std::string&>();
            return value.size() <= maximum && (!ascii || std::ranges::all_of(value,
                [](char character) { return character >= ' ' && character <= '~'; }));
        };
        if (tint == request.end() || !tint->is_array() || tint->size() != 3 ||
            !std::ranges::all_of(*tint, [](const Json& channel) {
                return channel.is_number() && channel.get<double>() >= 0.0 && channel.get<double>() <= 1.0;
            }) || !validText(label, 48, true) || !validText(action, 128, false)) {
            error = "Expected an RGB tint in 0–1, a printable ASCII label of up to 48 characters, and an action ID of up to 128 bytes.";
            return false;
        }
        entry["tint"] = *tint;
        entry["label"] = *label;
        entry["action"] = *action;
    } else {
        error = "Unknown button operation or missing settings.";
        return false;
    }
    if (entry.empty()) overrides.erase(id);
    replacement = overrides.empty() ? std::string{} : overrides.dump();
    return true;
}

bool StaticModelScene::Reimport(const World& world, std::span<const StaticModelInstance3D> savedPlacements,
                                std::string_view reference, const fs::path& staged, std::string& error) {
    const auto target = Resolve(reference, error);
    if (target.empty()) return false;
    std::error_code status;
    const auto source = fs::absolute(staged, status);
    if (status || !fs::equivalent(source.parent_path(), target.parent_path(), status) ||
        !fs::is_regular_file(fs::symlink_status(source, status)) ||
        !fs::is_regular_file(fs::symlink_status(target, status)) ||
        fs::equivalent(source, target, status) || status) {
        error = "Reimport requires a separate staged file beside the existing project model.";
        return false;
    }
    auto model = Model::Load(source, error);
    if (!model) return false;
    const auto* previous = Get(reference);
    const auto compatible = [&](const StaticModelInstance3D& placement) {
        const auto matches = [&](const std::string& path) {
            std::string unused;
            return !path.empty() && Resolve(path, unused) == target;
        };
        if (matches(placement.model)) {
            const auto overrides = Overrides(placement);
            for (const auto& [id, entry] : overrides.items()) {
                const auto* next = model->FindSocket(id);
                const auto* before = previous ? previous->FindSocket(id) : nullptr;
                if (!next || (before && before->shape != next->shape)) {
                    error = std::format("Reimport would remove or change socket '{}'. Resolve its saved settings first.", id);
                    return false;
                }
            }
        }
        for (const auto shape : {ButtonShape3D::Round, ButtonShape3D::Square, ButtonShape3D::Rect}) {
            if (matches(ButtonPath(placement, shape)) && (!model->button || model->button->shape != shape)) {
                error = std::format("Reimport would change the mapped {} button to an incompatible asset.", ShapeName(shape));
                return false;
            }
        }
        return true;
    };
    for (const auto [entity, instance] : world.Registry().view<const StaticModelInstance3D>().each())
        if (!compatible(instance)) return false;
    for (const auto& instance : savedPlacements)
        if (!compatible(instance)) return false;

    // Reserve the slot before replacing the file. The final pointer swap cannot fail.
    auto slot = models_.try_emplace(target).first;
    fs::rename(source, target, status);
    if (status) {
        error = std::format("Could not replace the project model: {}", status.message());
        return false;
    }
    slot->second = std::move(model);
    references_.clear();
    ClearPresses();
    return true;
}

bool StaticModelScene::HasVisibleModels(const World& world) {
    const auto view = world.Registry().view<const StaticModelInstance3D>();
    for (const auto [entity, instance] : view.each())
        if (Visible(instance)) return true;
    return false;
}

void StaticModelScene::Draw(World& world, FramebufferSize size, bool editing) {
    if (size.width <= 0 || size.height <= 0) return;
    const auto now = std::chrono::steady_clock::now();
    std::erase_if(presses_, [&](const auto& item) { return now - item.second >= std::chrono::milliseconds(420); });
    for (auto& [key, label] : labels_) label.used = false;
    std::vector<MeshPlacement3D> draws;
    const auto* gameplay = editing ? nullptr : world.Registry().ctx().find<WorldView3D>();
    auto* request = gameplay ? gameplay->indirect : nullptr;
    if (request && request->settings.IndirectLightingEnabled && !indirect_)
        indirect_ = std::make_unique<IndirectLighting3D>();
    const auto needsSnapshot = request && indirect_ && indirect_->NeedsSnapshot(*request, &world);
    std::vector<GISurface3D> geometry;
    Bounds bounds;
    const auto view = world.Registry().view<const StaticModelInstance3D>();
    for (const auto [entity, instance] : view.each()) {
        if (!Visible(instance)) continue;
        const auto pose = Pose(instance);
        if (!pose.IsValid()) continue;
        const auto* model = Get(instance.model);
        if (!model) continue;
        const auto matrix = pose.Matrix();
        bounds.Include(model->bounds, matrix);
        std::vector<bool> hidden(model->nodes.size());
        const auto overrides = Overrides(instance);
        const auto* name = needsSnapshot ? world.Registry().try_get<const Name>(entity) : nullptr;
        const bool contributes = needsSnapshot && (!gameplay->indirectGeometry ||
            gameplay->indirectGeometry(name ? std::string_view(name->value) : std::string_view{}, instance.model));
        auto* surfaces = contributes ? &geometry : nullptr;
        for (const auto& socket : model->sockets) {
            const auto state = State(overrides, socket.id);
            const bool occupied = state.Occupied(socket);
            if (socket.outline) hidden[*socket.outline] = !state.outline;
            std::string problem;
            const auto* installed = occupied ? Button(instance, socket.shape, problem) : nullptr;
            if (socket.preview) hidden[*socket.preview] = !occupied || installed;
            if (installed) {
                const auto frame = matrix * model->frames[socket.node];
                installed->DrawButton(draws, frame, state, PressDepth(entity, socket.id), Label(socket.shape, state.label),
                                      surfaces);
                bounds.Include(installed->bounds, frame);
            }
        }
        for (std::size_t index = 0; index < model->nodes.size(); ++index) {
            const auto& node = model->nodes[index];
            hidden[index] = hidden[index] || (node.parent && hidden[*node.parent]);
            if (!hidden[index])
                model->DrawNode(draws, index, matrix * model->frames[index], pxVec3f(1), nullptr, surfaces);
        }
    }
    for (auto label = labels_.begin(); label != labels_.end();) {
        if (label->second.used) {
            ++label;
        } else {
            label->second.texture.Destroy();
            label = labels_.erase(label);
        }
    }
    if (draws.empty()) return;
    if (!rendererAttempted_) {
        rendererAttempted_ = true;
        rendererReady_ = renderer_.Create();
        if (!rendererReady_) LogWarning("Could not create the static model renderer.");
    }
    if (!rendererReady_) return;

    if (gameplay && gameplay->frame) {
        auto frame = gameplay->frame(size);
        if (request && indirect_) {
            std::vector<Light3D> lights;
            if (needsSnapshot) {
                for (const auto& light : frame.lighting.lights)
                    if (!gameplay->indirectLight || gameplay->indirectLight(light)) lights.push_back(light);
            }
            frame.lighting.indirect = indirect_->Tick(*request, &world, std::move(geometry), std::move(lights));
        }
        ClearDepth();
        renderer_.DrawPlacements(frame.view, draws, frame.lighting);
        if (request) {
            auto& metrics = world.GetTelemetry();
            const auto& stats = request->statistics;
            if (request->settings.IndirectLightingEnabled)
                metrics.RecordTiming(metrics.RegisterTiming("GIUpdateTimeMs"), stats.GIUpdateTimeMs);
            if (stats.resolvedThisFrame)
                metrics.RecordTiming(metrics.RegisterTiming("GIResolveTimeMs"), stats.GIResolveTimeMs);
            if (stats.uploadedThisFrame)
                metrics.RecordTiming(metrics.RegisterTiming("GIVolumeUploadTimeMs"), stats.GIVolumeUploadTimeMs);
            metrics.SetGauge(metrics.RegisterGauge("ProbesUpdatedPerFrame", "cells"), double(stats.ProbesUpdatedPerFrame));
            metrics.SetGauge(metrics.RegisterGauge("GIMemoryUsage", "bytes"), double(stats.GIMemoryUsage));
            metrics.SetGauge(metrics.RegisterGauge("GIConvergenceTimeMs", "ms"), stats.GIConvergenceTimeMs);
            metrics.SetGauge(metrics.RegisterGauge("GIRaysTraced", "rays"), double(stats.GIRaysTraced));
            metrics.SetGauge(metrics.RegisterGauge("GIVirtualPointLights", "lights"), double(stats.GIVirtualPointLights));
            metrics.SetGauge(metrics.RegisterGauge("GIProgress", "%"), 100.0 * stats.progress);
        }
        return;
    }

    const auto center = (bounds.minimum + bounds.maximum) * 0.5;
    const auto radius = std::max(glm::length(bounds.maximum - center), 0.0001);
    constexpr double fov = 45.0;
    auto& framing = editing ? editFrame_ : playFrame_;
    if (!framing) {
        const double aspect = static_cast<double>(size.width) / size.height;
        const double halfAngle = std::atan(std::tan(glm::radians(fov * 0.5)) * std::min(aspect, 1.0));
        framing = Framing{center, radius, radius * 1.1 / std::sin(halfAngle)};
    }
    const auto& frame = *framing;
    // Track visible depth independently of the fixed camera pose. Moving a model
    // farther into the view must not reframe the other placements or clip at the old bounds.
    const auto& orientation = editing ? editorOrientation_ : kCameraOrientation;
    const auto forward = orientation * kForward;
    const auto position = frame.center + kCameraBackward * frame.distance +
                          (editing ? editorTranslation_ : pxVec3(0.0));
    const auto halfExtent = (bounds.maximum - bounds.minimum) * 0.5;
    const double depthExtent = glm::dot(glm::abs(forward), halfExtent);
    const double depth = glm::dot(center - position, forward);
    const double clipPadding = frame.radius * 0.01;
    const double nearClip = std::max(frame.radius / 1024.0, depth - depthExtent - clipPadding);
    const double farClip = std::max(nearClip + clipPadding, depth + depthExtent + clipPadding);
    Camera3D camera;
    camera.SetViewport(size);
    if (!camera.LookAt(position, position + forward, orientation * kScreenUp) ||
        !camera.SetPerspective(fov, nearClip, farClip)) return;
    const auto view3D = camera.MakeView();
    pxMat4 navigation(1.0);
    if (editing) {
        // Apply pan and cursor-anchored zoom in the image plane.
        // Using clip space keeps the same anchor for every depth in the 3D image.
        const double zoom = editorNavigation_.Zoom();
        const auto offset = editorNavigation_.Center();
        navigation[0][0] = navigation[1][1] = zoom;
        navigation[3][0] = -2.0 * offset.x * zoom / size.width;
        navigation[3][1] = 2.0 * offset.y * zoom / size.height;
    }
    static constexpr std::array lights{
        Light3D{.kind = LightKind3D::Directional, .direction = {-0.7, -1.0, -0.8}, .intensity = 2.0f}
    };
    Lighting3D lighting;
    lighting.ambient = pxVec3f(0.65f);
    lighting.lights = lights;
    ClearDepth();
    renderer_.DrawPlacements({view3D.ViewMatrix(), navigation * view3D.ProjectionMatrix(), size}, draws, lighting);
}

} // namespace pixie

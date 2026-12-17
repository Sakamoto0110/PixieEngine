#pragma once

#include "pixie/core/FramebufferSize.hpp"
#include "pixie/render/2d/Camera2D.hpp"
#include "pixie/render/3d/MeshRenderer3D.hpp"
#include "pixie/runtime/ModelAsset3D.hpp"

#include <entt/entity/entity.hpp>
#include <chrono>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <string_view>

namespace pixie {

class World;
class Input;
class RenderTarget;
class IndirectLighting3D;

// Model resources belong to the project session, independently of any one World.
class StaticModelScene {
public:
    StaticModelScene();
    ~StaticModelScene();

    void SetFolder(const std::filesystem::path& folder);
    void Reset();
    void ClearPresses();
    void FrameOnNextDraw(bool editing);
    void Navigate(FramebufferSize size, const Input& input, double seconds);
    static bool HasVisibleModels(const World& world);
    bool BindMultisampledViewport(FramebufferSize size);
    void ResolveMultisampledViewport(const RenderTarget& target) const;
    void Draw(World& world, FramebufferSize size, bool editing);
    bool Reimport(const World& world, std::span<const StaticModelInstance3D> savedPlacements,
                  std::string_view reference, const std::filesystem::path& staged, std::string& error);
    std::string Inspect(const World& world, entt::entity entity, std::string_view socket, std::string& error);
    bool Edit(const StaticModelInstance3D& instance, entt::entity entity, std::string_view request,
              bool editing, std::string& replacement, std::string& error);

private:
    struct Framing {
        pxVec3 center;
        double radius;
        double distance;
    };

    struct Model;
    Model* Get(std::string_view reference);
    const Model* Button(const StaticModelInstance3D& instance, ButtonShape3D shape, std::string& error);
    const Texture* Label(ButtonShape3D shape, const std::string& text);
    double PressDepth(entt::entity entity, std::string_view socket);
    std::filesystem::path Resolve(std::string_view reference, std::string& error) const;
    void ReleaseMultisampledViewport();

    std::filesystem::path folder_;
    std::map<std::filesystem::path, std::unique_ptr<Model>> models_;
    std::map<std::string, std::filesystem::path, std::less<>> references_;
    struct LabelResource { Texture texture; bool used = true; };
    std::map<std::pair<ButtonShape3D, std::string>, LabelResource> labels_;
    std::map<std::pair<entt::entity, std::string>, std::chrono::steady_clock::time_point> presses_;
    std::optional<Framing> editFrame_, playFrame_;
    Camera2D editorNavigation_;
    pxVec3 editorTranslation_{0.0};
    glm::dquat editorOrientation_;
    MeshRenderer3D renderer_;
    std::unique_ptr<IndirectLighting3D> indirect_;
    std::optional<GLsizei> viewportSamples_;
    FramebufferSize multisampledSize_{};
    GLuint multisampledFramebuffer_ = 0;
    GLuint multisampledColor_ = 0;
    GLuint multisampledDepth_ = 0;
    bool rendererAttempted_ = false;
    bool rendererReady_ = false;
};

} // namespace pixie

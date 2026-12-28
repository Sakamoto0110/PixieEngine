#include "pixie/runtime/ProjectSession.hpp"
#include "SceneSave.hpp"
#include "DestinationRuntime.hpp"
#include "StaticModelScene.hpp"

#include "pixie/runtime/Culling.hpp"
#include "pixie/runtime/Picking.hpp"

#include "pixie/render/RenderTarget.hpp"
#include "pixie/render/gl/GlLoader.hpp"
#include "pixie/core/Log.hpp"
#include "pixie/runtime/Hud.hpp"
#include "pixie/runtime/LightingDrawing.hpp"
#include "pixie/runtime/ParticleStep.hpp"
#include "pixie/runtime/Scene.hpp"
#include "pixie/runtime/SceneProject.hpp"
#include "pixie/runtime/PathDrawing.hpp"
#include "pixie/runtime/ScreenCanvas.hpp"
#include "pixie/runtime/ShapeDrawing.hpp"
#include "pixie/runtime/SpriteAnimation.hpp"
#include "pixie/runtime/SceneMovement2D.hpp"
#include "pixie/runtime/SpriteDrawing.hpp"
#include "pixie/runtime/WorldView3D.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <stdexcept>

namespace pixie {
namespace { std::atomic<std::uint64_t> nextSessionIdentity{1}; }

ProjectSession::ProjectSession(std::unique_ptr<Project> project, SessionSettings settings, ProjectFactory candidateFactory,
                               ProjectFactory destinationFactory)
    : identity_(nextSessionIdentity.fetch_add(1)), candidateFactory_(std::move(candidateFactory)),
      destinationFactory_(std::move(destinationFactory)), project_(std::move(project)), settings_(settings),
      stepper_(settings.updateRate), models_(std::make_unique<StaticModelScene>()) {
    DescribeRuntimeComponents(types_);
    project_->Describe(types_);
}

ProjectSession::~ProjectSession() {
    // The World may hold no GL objects, but the renderers do: Stop must have run.
    world_.reset();
}

bool ProjectSession::OpenProject(const std::filesystem::path& folder) {
    OpenedProject opened = OpenProjectFolder(folder);
    if (!opened.ok) {
        error_ = opened.error;
        return false;
    }
    const std::optional<DestinationId> destination = opened.file.HasIndependentDestinations()
        ? std::optional{kWorldDestination} : std::nullopt;
    if (destination && !SupportsIndependentDestinations()) {
        error_ = "independent destinations require a factory-qualified project";
        return false;
    }
    std::string text;
    if (!ReadDestination(opened, kWorldDestination, text)) return false;
    // Read into isolated storage before changing the current project or World.
    World check;
    if (const SceneReport report = ReadScene(check, types_, text); !report.ok) {
        error_ = std::format("{}: {}", opened.file.startScene, report.error);
        return false;
    }
    std::error_code identityError;
    const bool sameProject = opened_ && std::filesystem::equivalent(opened_->folder, opened.folder, identityError)
        && !identityError;
    if (started_ && !BuildDestination(true, text, destination, {}, nullptr, destination.has_value())) return false;
    audio_.SetFolder(opened.folder);
    images_.SetFolder(opened.folder);
    outlines_.SetFolder(opened.folder);
    fonts_.SetFolder(opened.folder);
    if (!sameProject) models_->SetFolder(opened.folder);
    nextImageCheck_ = {};
    destinationPreloads_.clear();
    opened_ = std::move(opened);
    savedScene_.swap(text);
    sceneText_.clear();
    retainedEdit_.reset();
    mode_ = SessionMode::Edit;
    models_->FrameOnNextDraw(true);
    unsaved_ = false;
    if (!sameProject) { SetViewportEnvironment({}); SetViewportCamera({}); }
    error_.clear();
    return true;
}

std::string_view ProjectSession::ProjectName() const {
    return opened_ ? std::string_view(opened_->file.name) : project_->Name();
}

bool ProjectSession::Start(FramebufferSize size) {
    error_.clear();
    if (!shapes_.Create() || !particles_.Create() || !sprites_.Create() || !paths_.Create() || !lighting_.Create()) {
        return false;
    }
    const Camera2D previousCamera = camera_;
    camera_.SetViewport(size);
    if (!Build(true, sceneText_.empty() ? savedScene_ : sceneText_)) {
        camera_ = previousCamera;
        lighting_.Destroy();
        paths_.Destroy();
        sprites_.Destroy();
        particles_.Destroy();
        shapes_.Destroy();
        return false;
    }
    started_ = true;
    return true;
}

void ProjectSession::Stop() {
    audio_.Reset();
    destinationPreloads_.clear();
    ++worldRevision_;
    world_.reset();
    retainedEdit_.reset();
    target_.Destroy();
    models_->Reset();
    images_.ReleaseAll();
    fonts_.ReleaseAll();
    text_.Destroy();
    nextImageCheck_ = {};
    lighting_.Destroy();
    paths_.Destroy();
    sprites_.Destroy();
    particles_.Destroy();
    shapes_.Destroy();
    started_ = false;
}

bool ProjectSession::ReimportStaticModel(std::string_view reference, const std::filesystem::path& staged,
                                          std::string& error) {
    if (!started_ || !opened_ || mode_ != SessionMode::Edit) {
        error = "Open a project in Edit mode to reimport a static model.";
        return false;
    }
    std::vector<StaticModelInstance3D> savedPlacements;
    const auto collect = [&](DestinationId destination) {
        std::string text;
        if (!ReadDestination(*opened_, destination, text)) {
            error = error_;
            return false;
        }
        World saved;
        const auto report = ReadScene(saved, types_, text);
        if (!report.ok) {
            error = report.error;
            return false;
        }
        for (const auto [entity, placement] : saved.Registry().view<const StaticModelInstance3D>().each())
            savedPlacements.push_back(placement);
        return true;
    };
    if (!collect(kWorldDestination)) return false;
    for (const auto& destination : opened_->file.independentScenes)
        if (!collect(destination.id)) return false;
    return models_->Reimport(*world_, savedPlacements, reference, staged, error);
}

std::string ProjectSession::InspectStaticModel(entt::entity entity, std::string_view socket, std::string& error) {
    if (!world_) {
        error = "Open a world before inspecting an assembly.";
        return {};
    }
    return models_->Inspect(*world_, entity, socket, error);
}

bool ProjectSession::EditModelButton(entt::entity entity, std::string_view request, std::string& error) {
    auto* instance = world_ && world_->Registry().valid(entity)
        ? world_->Registry().try_get<StaticModelInstance3D>(entity) : nullptr;
    if (!instance || instance->model.empty()) {
        error = "Select a placement with a static model assigned.";
        return false;
    }
    auto replacement = instance->slotOverrides;
    if (!models_->Edit(*instance, entity, request, mode_ == SessionMode::Edit, replacement, error)) return false;
    if (replacement != instance->slotOverrides) {
        const bool authored = world_->Registry().all_of<SceneId>(entity);
        if (authored) BeginAuthoredMutation();
        instance->slotOverrides.swap(replacement);
        if (authored) MarkChanged();
    }
    return true;
}

bool ProjectSession::HasVisibleStaticModels() const {
    return world_ && StaticModelScene::HasVisibleModels(*world_);
}

ViewportDimension ProjectSession::ResolvedViewportDimension() const {
    if (world_) {
        const auto dimension = GetSceneDimension(*world_);
        if (dimension == SceneDimension::TwoD) return ViewportDimension::TwoD;
        if (dimension == SceneDimension::ThreeD) return ViewportDimension::ThreeD;
    }
    if (viewportDimension_ != ViewportDimension::Automatic) return viewportDimension_;
    return HasVisibleStaticModels() ? ViewportDimension::ThreeD : ViewportDimension::TwoD;
}

bool ProjectSession::FrameStaticModels() {
    if (mode_ != SessionMode::Edit || ResolvedViewportDimension() != ViewportDimension::ThreeD || !HasVisibleStaticModels())
        return false;
    models_->FrameOnNextDraw(true);
    return true;
}

bool ProjectSession::SetSceneDimension(SceneDimension dimension) {
    error_.clear();
    if (!opened_ || mode_ != SessionMode::Edit || !world_) {
        error_ = "Open a project in Edit to set the world dimension.";
        return false;
    }
    if (dimension != SceneDimension::TwoD && dimension != SceneDimension::ThreeD) {
        error_ = "Choose a 2D or 3D world.";
        return false;
    }
    if (dimension == GetSceneDimension(*world_)) return true;
    RefreshAuthoringPreview();
    const auto text = SceneTextWithDimension(WriteScene(*world_, types_), dimension, error_);
    if (text.empty() || !RestoreAuthoredScene(text, nullptr, true, true)) return false;
    BeginAuthoredMutation();
    return true;
}

namespace {

bool ResizeSceneTarget(RenderTarget& target, FramebufferSize size, const World& world) {
    if (!target.HasDepth() && StaticModelScene::HasVisibleModels(world))
        return target.CreateWithDepth(size);
    return target.Resize(size);
}

} // namespace

bool ProjectSession::Build(bool resetCamera, std::string_view sceneText, SceneBuildTimings* timings, bool validateMovement) {
    const std::optional<DestinationId> destination = opened_ && opened_->file.HasIndependentDestinations()
        ? std::optional{ActiveDestinationId()} : std::nullopt;
    return BuildDestination(resetCamera, sceneText, destination, DestinationOutcome(), timings, validateMovement);
}

bool ProjectSession::BuildDestination(bool resetCamera, std::string_view sceneText,
                                      std::optional<DestinationId> destination, DestinationTransition transition,
                                      SceneBuildTimings* timings, bool validateMovement, RetainedEdit* retainEdit,
                                      std::optional<std::string_view> payload, bool restoringCheckpoint) {
    const auto preparing = std::chrono::steady_clock::now();
    // Declaration order also governs failed-candidate teardown: World, types, Project.
    std::unique_ptr<Project> candidateProject;
    ComponentTypes candidateTypes;
    std::unique_ptr<World> candidate;
    Camera2D candidateCamera = camera_;
    std::vector<std::string> warnings;
    if (resetCamera) {
        candidateCamera.SetCenter(pxPoint(0.0, 0.0));
        candidateCamera.SetZoom(1.0);
        candidateCamera.SetTiltDegrees(0.0);
    }
    try {
        const auto& factory = destination && destinationFactory_ ? destinationFactory_ : candidateFactory_;
        if (destination && !factory) throw std::runtime_error("independent destinations require a factory-qualified project");
        if (factory) {
            if (!sceneText.empty()) {
                if (const auto problem = SceneImportAdmissionError(types_, sceneText); !problem.empty()) {
                    error_ = problem;
                    return false;
                }
            }
            candidateProject = factory();
            if (candidateProject.get() == project_.get()) {
                candidateProject.release(); // A broken factory must not destroy the live Project.
                throw std::runtime_error("candidate factory returned the published Project");
            }
            if (!candidateProject) throw std::runtime_error("candidate factory returned no Project");
            DescribeRuntimeComponents(candidateTypes);
            candidateProject->Describe(candidateTypes);
            if (!types_.SameSchema(candidateTypes)) throw std::runtime_error("candidate component schema changed");
        }
        candidate = std::make_unique<World>(settings_.seed);
        if (destination) {
            candidate->Registry().ctx().emplace<detail::DestinationRuntime>(detail::DestinationRuntime{
                *destination, transition.status, transition.requested, std::string(transition.diagnostic), false,
                transition.arrival, std::nullopt, payload ? std::optional<std::string>(*payload) : std::nullopt,
                restoringCheckpoint});
        }
        for (const auto& action : (candidateProject ? candidateTypes : types_).TriggerActions()) {
            candidate->Triggers().Subscribe(action.id, action.name, action.function, action.source);
        }
        if (!sceneText.empty()) {
            const SceneReport report = ReadScene(*candidate, candidateProject ? candidateTypes : types_, sceneText);
            if (!report.ok) {
                error_ = std::format("{}: the scene could not be read: {}", ProjectName(), report.error);
                return false;
            }
            warnings = report.warnings;
        }
        const int authoredFormat = SceneFormatVersion(*candidate);
        const auto dimension = GetSceneDimension(*candidate);
        if (dimension != SceneDimension::ThreeD) AddSpriteAnimationStep(*candidate, images_);
        (candidateProject ? *candidateProject : *project_).Build(*candidate, candidateCamera);
        if (auto* state = candidate->Registry().ctx().find<detail::DestinationRuntime>()) state->payload.reset();
        if (auto problem = ValidateSceneDimension(*candidate, candidateProject ? candidateTypes : types_, dimension);
            !problem.empty()) {
            error_ = std::move(problem);
            return false;
        }
        if (dimension != SceneDimension::ThreeD) {
            // After Build so a project that adds the step itself keeps its place.
            AddParticleStep(*candidate);
            InstallSceneMovement2D(*candidate);
            SyncSceneMovement2D(*candidate);
        }
        if (candidateProject) {
            if (SceneFormatVersion(*candidate) != authoredFormat) throw std::runtime_error("candidate Build changed the authored scene format");
            if (!types_.SameSchema(candidateTypes)) throw std::runtime_error("candidate component schema changed during Build");
            if (const auto problem = ValidateV2SceneSnapshot(*candidate, candidateTypes); !problem.empty()) {
                error_ = problem;
                return false;
            }
        }
        if (validateMovement && dimension != SceneDimension::ThreeD) {
            const auto problems = SceneMovementErrors2D(*candidate);
            if (!problems.empty()) {
                error_ = std::format("candidate movement is invalid: {}", problems.front());
                return false;
            }
        }
        candidate->Registry().ctx().emplace<AudioPlayer*>(&audio_);
        if (world_) {
            const auto* previousHud = world_->Registry().ctx().find<Hud>();
            if (previousHud && previousHud->inputStarted_) GetHud(*candidate).ContinueInput(*previousHud);
        }
    } catch (const std::exception& failure) {
        error_ = std::format("{}: World build failed: {}", ProjectName(), failure.what());
        return false;
    } catch (...) {
        error_ = std::format("{}: World build failed: unknown exception", ProjectName());
        return false;
    }
    const auto lights = candidate->Registry().view<const Light2D>();
    if (lights.begin() != lights.end() && ReadPresentation2D(*candidate).lighting == LightingState2D::Absent) {
        LogWarning(std::format("{}: the scene has lights but no LightingSettings2D, so it is drawn unlit", ProjectName()));
    }
    // Formatting/logging can fail: finish it before the irreversible storage publication.
    for (const std::string& warning : warnings) {
        LogWarning(std::format("{}: {}", ProjectName(), warning));
    }
    const auto publishing = std::chrono::steady_clock::now();
    // No handle into the old World remains valid after this point. A failed read never reaches it.
    // Publish only after the read, project Build and requested movement admission succeed.
    input_.EndUpdate();
    const bool dimensionChanged = world_ && GetSceneDimension(*world_) != GetSceneDimension(*candidate);
    world_.swap(candidate);
    models_->ClearPresses();
    if (resetCamera || dimensionChanged) models_->FrameOnNextDraw(mode_ == SessionMode::Edit && !retainEdit);
    images_.SetAnimationTime(world_->Elapsed());
    authoringPreviewDirty_ = false;
    if (candidateProject) {
        types_.Swap(candidateTypes);
        project_.swap(candidateProject);
    }
    camera_ = candidateCamera;
    ++worldRevision_;
    if (retainEdit) {
        retainEdit->world.swap(candidate);
        retainEdit->types.Swap(candidateTypes);
        retainEdit->project.swap(candidateProject);
    }
    candidate.reset();
    // Retired callbacks/descriptors must be gone before their matching Project.
    { ComponentTypes retiredTypes; candidateTypes.Swap(retiredTypes); }
    candidateProject.reset();
    error_.clear();
    if (timings != nullptr) {
        timings->preparationMilliseconds = std::chrono::duration<double, std::milli>(publishing - preparing).count();
        timings->publicationMilliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - publishing).count();
    }
    return true;
}

void ProjectSession::Reset() {
    error_.clear();
    if (opened_ && opened_->file.HasIndependentDestinations() && mode_ == SessionMode::Play) {
        std::string saved;
        if (ReadDestination(*opened_, ActiveDestinationId(), saved) && Build(false, saved, nullptr, true)) stepper_.Drop();
        return;
    }
    std::string nextSceneText = sceneText_.empty() ? savedScene_ : sceneText_;
    if (world_) {
        if (!candidateFactory_ && !(opened_ && opened_->file.HasIndependentDestinations())) project_->Capture(*world_);
        if (opened_) {
            try {
                nextSceneText = WriteScene(*world_, types_);
            } catch (const std::runtime_error& error) {
                error_ = error.what();
                return;
            }
        }
    }
    if (!Build(!opened_, nextSceneText)) return;
    // A Play reset can rebuild runtime state but cannot replace the retained Edit snapshot.
    if (mode_ == SessionMode::Edit) sceneText_.swap(nextSceneText);
    stepper_.Drop();
}

bool ProjectSession::RestoreAuthoredScene(std::string_view snapshot) {
    return RestoreAuthoredScene(snapshot, nullptr);
}

bool ProjectSession::RestoreAuthoredScene(std::string_view snapshot, SceneBuildTimings* timings, bool validateMovement,
                                         bool preserveRandom) {
    if (!opened_ || mode_ != SessionMode::Edit || !world_) {
        error_ = "an open project in Edit with an active World is required to restore an authored scene";
        return false;
    }
    std::string nextSceneText(snapshot);
    const Random previousRandom = world_->GetRandom();
    if (!Build(false, nextSceneText, timings, validateMovement)) return false;
    if (preserveRandom && world_->GetRandom().Seed() == previousRandom.Seed()) world_->GetRandom() = previousRandom;
    sceneText_.swap(nextSceneText);
    unsaved_ = true;
    stepper_.Drop();
    return true;
}

bool ProjectSession::Play() {
    if (!opened_) {
        error_ = "no project is open, so there is no scene to play";
        return false;
    }
    if (mode_ == SessionMode::Play) {
        return true;
    }
    if (opened_->file.HasIndependentDestinations()) return PlayIndependentProject();
    std::string nextPlayedFrom;
    try {
        RefreshAuthoringPreview();
        nextPlayedFrom = WriteScene(*world_, types_);
    } catch (const std::runtime_error& error) {
        error_ = error.what();
        return false;
    }
    if (!Build(false, nextPlayedFrom)) return false;
    sceneText_.swap(nextPlayedFrom);
    mode_ = SessionMode::Play;
    models_->FrameOnNextDraw(false);
    paused_ = false;
    stepper_.Drop();
    return true;
}

bool ProjectSession::StopPlaying() {
    if (!opened_) {
        error_ = "no project is open, so there is no scene to go back to";
        return false;
    }
    if (mode_ == SessionMode::Edit) {
        return true;
    }
    if (retainedEdit_) return RestoreRetainedEdit();
    if (!Build(false, sceneText_)) return false;
    mode_ = SessionMode::Edit;
    models_->ClearPresses();
    audio_.Reset();
    stepper_.Drop();
    return true;
}

bool ProjectSession::Save() {
    if (!opened_) {
        error_ = "no project is open, so there is nowhere to save";
        return false;
    }
    if (opened_->file.HasIndependentDestinations() && mode_ == SessionMode::Play) {
        error_ = "stop Play before saving an independent destination project";
        return false;
    }
    const auto path = opened_->DestinationPath(ActiveDestinationId(), error_);
    if (path.empty()) return false;
    std::vector<std::string> warnings;
    std::string text;
    try {
        RefreshAuthoringPreview();
        text = mode_ == SessionMode::Play ? sceneText_ : WriteScene(*world_, types_, &warnings);
    } catch (const std::runtime_error& error) {
        error_ = error.what();
        return false;
    }
    for (const std::string& warning : warnings) {
        LogWarning(std::format("{}: {}", ProjectName(), warning));
    }
    if (const SceneReport saved = detail::SaveSceneText(text, path, savedScene_); !saved.ok) {
        error_ = saved.error;
        return false;
    }
    savedScene_.swap(text);
    if (mode_ == SessionMode::Edit) sceneText_.clear();
    unsaved_ = false;
    error_.clear();
    return true;
}

void ProjectSession::MarkChanged() {
    if (opened_ && mode_ == SessionMode::Edit) {
        unsaved_ = true;
        authoringPreviewDirty_ = true;
    }
}

void ProjectSession::RefreshAuthoringPreview() {
    if (!authoringPreviewDirty_ || mode_ != SessionMode::Edit) return;
    project_->RefreshAuthoringPreview(*world_);
    authoringPreviewDirty_ = false;
}

bool ProjectSession::ConvertStartSceneToV2() {
    if (!opened_ || mode_ != SessionMode::Edit || !world_) {
        error_ = "conversion requires an open project in Edit";
        return false;
    }
    std::string converted;
    const auto path = opened_->DestinationPath(ActiveDestinationId(), error_);
    if (path.empty()) return false;
    const auto report = detail::ConvertSceneFile(*world_, types_, path, &converted, savedScene_);
    if (!report.ok) { error_ = report.error; return false; }
    // The file is committed: only nonallocating state changes remain.
    savedScene_.swap(converted);
    sceneText_.clear();
    unsaved_ = false;
    ++authoredRevision_;
    error_.clear();
    return true;
}

void ProjectSession::BeginAuthoredMutation() {
    if (opened_ && mode_ == SessionMode::Edit) ++authoredRevision_;
}

void ProjectSession::Resize(FramebufferSize size) {
    camera_.SetViewport(size);
}

std::optional<ViewportEnvironment2D> ProjectSession::ViewportEnvironment() const {
    if (!world_) return std::nullopt;
    return ResolveViewportEnvironment2D(*world_, environmentSelection_);
}

void ProjectSession::Update(double delta, const Input& input) {
    if (mode_ == SessionMode::Edit) {
        return;
    }
    {
        struct RequestPhase {
            detail::DestinationRuntime* state;
            explicit RequestPhase(World& world) : state(world.Registry().ctx().find<detail::DestinationRuntime>()) {
                if (state) state->acceptsRequests = true;
            }
            ~RequestPhase() { if (state) state->acceptsRequests = false; }
        } requestPhase(*world_);
        auto* hud = world_->Registry().ctx().find<Hud>();
        const auto viewport = camera_.Viewport();
        const Input& gameplay = hud ? hud->RouteInput(input, {double(viewport.width), double(viewport.height)}) : input;
        project_->BeforeStep(*world_, camera_, gameplay);
        const auto start = std::chrono::steady_clock::now();
        world_->Step(delta, gameplay);
        images_.SetAnimationTime(world_->Elapsed());
        lastStepMilliseconds_ =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    }
    FinishDestinationRequest();
}

void ProjectSession::Advance(double frameDelta) {
    if (mode_ == SessionMode::Edit) {
        if (ResolvedViewportDimension() == ViewportDimension::ThreeD)
            models_->Navigate(camera_.Viewport(), input_, frameDelta);
        else
            PanAndZoom(camera_, input_);
        input_.EndUpdate();
        return;
    }
    if (paused_) {
        return;
    }
    stepper_.Advance(frameDelta * timeScale_, [this](const FrameTime& time) {
        Update(time.delta, input_);
        input_.EndUpdate();
    });
}

void ProjectSession::StepOnce() {
    if (mode_ == SessionMode::Edit) {
        return;
    }
    Update(stepper_.StepSeconds(), input_);
    input_.EndUpdate();
}

void ProjectSession::SetTimeScale(double scale) {
    timeScale_ = std::clamp(scale, kMinTimeScale, kMaxTimeScale);
}

void ProjectSession::SetPaused(bool paused) {
    paused_ = paused;
    stepper_.Drop();
}

double ProjectSession::Alpha() const {
    return paused_ || mode_ == SessionMode::Edit ? 1.0 : stepper_.RenderTime(0.0, 0).alpha;
}

namespace {

// How far beyond the screen's edges, in view pixels, a session still draws.
constexpr double kCullPadding = 32.0;

} // namespace

bool ProjectSession::DrawsStaticModels() const {
    const auto dimension = GetSceneDimension(*world_);
    const bool view3D = dimension == SceneDimension::ThreeD ||
        (dimension == SceneDimension::Legacy &&
         (mode_ != SessionMode::Edit || ResolvedViewportDimension() == ViewportDimension::ThreeD));
    return view3D && HasVisibleStaticModels();
}

bool ProjectSession::CapturesPointer() const {
    if (!world_ || mode_ != SessionMode::Play || paused_ || GetSceneDimension(*world_) != SceneDimension::ThreeD)
        return false;
    const auto* view = world_->Registry().ctx().find<WorldView3D>();
    return view && view->capturesPointer;
}

void ProjectSession::Render(double alpha) {
    RefreshAuthoringPreview();
    shapes_.SetPolygonAntialiasing(polygonAntialiasingOverride_.value_or(DefaultPolygonAntialiasing()));
    const Camera2D camera = ResolvedCamera().camera;
    const pxColorRgba background = project_->Background();
    const auto dimension = GetSceneDimension(*world_);
    if (dimension == SceneDimension::ThreeD) {
        pixie::ClearColor(background.r / 255.0f, background.g / 255.0f, background.b / 255.0f, 1.0f);
        if (DrawsStaticModels()) models_->Draw(*world_, camera.Viewport(), mode_ == SessionMode::Edit);
        DrawScreenLayer(camera);
        return;
    }
    const ViewportEnvironment2D environment = ResolveViewportEnvironment2D(*world_, environmentSelection_);
    const bool fallback = environment.kind == EnvironmentResolutionKind2D::RemovedSceneFallback;
    if (fallback && !environmentFallbackReported_) LogWarning(environment.diagnostic);
    environmentFallbackReported_ = fallback;
    // Absent or disabled lighting draws exactly as an unlit scene. A disabled
    // component retains its authored values for later re-enabling.
    LightingSettings2D resolvedLighting = ResolveLightingSettings2D(*world_,
        environmentSelection_.kind == EnvironmentSelectionKind2D::Scene ? environmentSelection_.scene.value : 0);
    if (viewOverride_) {
        resolvedLighting.exposure = viewOverride_->exposure;
        resolvedLighting.toneMapping = static_cast<LightToneMapping2D>(viewOverride_->toneMapping);
        resolvedLighting.bloom = viewOverride_->bloom; resolvedLighting.bloomThreshold = viewOverride_->bloomThreshold;
        resolvedLighting.bloomIntensity = viewOverride_->bloomIntensity;
    }
    const LightingSettings2D* lighting = environment.lighting.state == LightingState2D::Configured ? &resolvedLighting : nullptr;
    if (lighting != nullptr) {
        lighting_.BeginWorld(camera.Viewport(), background);
    } else {
        pixie::ClearColor(background.r / 255.0f, background.g / 255.0f, background.b / 255.0f, 1.0f);
    }
    if (const auto now = std::chrono::steady_clock::now(); now >= nextImageCheck_) {
        images_.CheckForChanges();
        nextImageCheck_ = now + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                                    std::chrono::duration<double>(SpriteImages::kCheckInterval));
    }
    const TextSources texts{fonts_, text_, camera.Zoom()};
    // Only what may show on screen is submitted.
    const pxRect view = PaddedView(camera, kCullPadding);
    SubmitSprites(*world_, sprites_, images_, alpha, &texts, &view);
    sprites_.Flush(camera.MakeView(), 0);
    SubmitPaths(*world_, paths_, alpha, &view);
    paths_.Flush(camera.MakeView());
    sprites_.Flush(camera.MakeView());
    if (lighting != nullptr) {
        // Emissive pools glow in the emission pass instead of being lit.
        DrawParticlePools(*world_, particles_, camera, alpha, false);
    } else {
        DrawParticles(*world_, particles_, camera, alpha);
    }
    SubmitShapes(*world_, shapes_, alpha, &view);
    std::size_t sceneLights = 0;
    if (lighting != nullptr) {
        Telemetry& telemetry = world_->GetTelemetry();
        if (lightingMetrics_.world != worldRevision_) {
            lightingMetrics_ = {telemetry.RegisterTiming("lighting.cpu"), telemetry.RegisterTiming("lighting.gpu.lights"),
                                telemetry.RegisterTiming("lighting.gpu.shadows"), telemetry.RegisterTiming("lighting.gpu.combine"),
                                telemetry.RegisterGauge("lighting.lights"), telemetry.RegisterGauge("lighting.shadowed_lights"),
                                telemetry.RegisterGauge("lighting.shadowed_lights_dropped"),
                                telemetry.RegisterGauge("lighting.occluder_edges"), telemetry.RegisterGauge("lighting.particle_lights"),
                                telemetry.RegisterGauge("lighting.particle_lights_dropped"), worldRevision_,
                                lightingMetrics_.gpuSample};
        }
        int shadowedDropped = 0;
        int particleDropped = 0;
        {
            const TelemetryScope cpu(telemetry, lightingMetrics_.cpu);
            // World shapes are part of the lit image; gizmos and overlays are drawn over it, unlit.
            shapes_.Flush(camera.MakeView());
            if (HasLightReceivers(*world_)) {
                lighting_.BeginReceivers();
                DrawLightingPass(alpha, texts, view, LightingPass::Receivers, camera);
            }
            if (HasEmission(*world_)) {
                lighting_.BeginEmission();
                DrawLightingPass(alpha, texts, view, LightingPass::Emission, camera);
                particles_.SetEmissionPass(true);
                DrawParticlePools(*world_, particles_, camera, alpha, true);
                particles_.SetEmissionPass(false);
            }
            if (lighting->normalMaps && HasNormalMaps(*world_)) {
                lighting_.BeginNormals();
                sprites_.SetLightingPass(LightingPass::Normals);
                SubmitSpriteNormals(*world_, sprites_, images_, alpha, &texts, &view);
                sprites_.Flush(camera.MakeView());
                sprites_.SetLightingPass(LightingPass::Color);
            }
            GatherLights(*world_, alpha, &view, lights_);
            shadowedDropped = CapShadowedLights(lights_, ShadowedLightCap(lighting->quality), view);
            sceneLights = lights_.size();
            particleDropped = GatherParticleLights(*world_, alpha, &view, lighting->maxParticleLights, lights_);
            GatherOccluders(*world_, alpha, occluders_, &outlines_, &images_);
            LightingParameters parameters = MakeLightingParameters(*lighting);
            parameters.view = LightingDebugView(LightingDebug());
            lighting_.Finish(camera.MakeView(), parameters, lights_, occluders_);
        }
        telemetry.SetGauge(lightingMetrics_.lights, static_cast<double>(lighting_.LastLightCount()));
        telemetry.SetGauge(lightingMetrics_.shadowed, static_cast<double>(lighting_.LastShadowedCount()));
        telemetry.SetGauge(lightingMetrics_.shadowedDropped, shadowedDropped);
        telemetry.SetGauge(lightingMetrics_.edges, static_cast<double>(occluders_.size()));
        telemetry.SetGauge(lightingMetrics_.particleLights, static_cast<double>(lights_.size() - sceneLights));
        telemetry.SetGauge(lightingMetrics_.particleDropped, particleDropped);
        if (const LightingGpuTimes& gpu = lighting_.GpuTimes(); gpu.sample != lightingMetrics_.gpuSample) {
            lightingMetrics_.gpuSample = gpu.sample;
            telemetry.RecordTiming(lightingMetrics_.gpuLights, gpu.lights);
            telemetry.RecordTiming(lightingMetrics_.gpuShadows, gpu.shadows);
            telemetry.RecordTiming(lightingMetrics_.gpuCombine, gpu.combine);
        }
    }
    const bool editing = mode_ == SessionMode::Edit;
    if (DrawsStaticModels()) {
        shapes_.Flush(camera.MakeView());
        models_->Draw(*world_, camera.Viewport(), editing);
    }
    if (mode_ == SessionMode::Edit) {
        SyncSceneMovement2D(*world_);
        if (!physicsDebugExplicit_) DrawMovementGizmos2D(*world_, shapes_, camera);
    }
    if (physicsDebugExplicit_) DrawPhysicsDebug2D(*world_, shapes_, camera, physicsDebug_);
    if (lighting != nullptr && LightingDebug() != 0) {
        DrawLightingDebug2D(std::span<const LightInstance>(lights_.data(), sceneLights), occluders_, shapes_, camera,
                            LightingDebug());
    }
    project_->DrawOverlay(*world_, shapes_, camera);
    shapes_.Flush(camera.MakeView());

    DrawScreenLayer(camera);
}

void ProjectSession::RenderBoundTarget(RenderTarget& target, double alpha) {
    if (!target.HasDepth() || !DrawsStaticModels() || !models_->BindMultisampledViewport(target.Size())) {
        target.Bind();
        Render(alpha);
        return;
    }
    struct RestoreMultisampling {
        GLboolean enabled = glIsEnabled(GL_MULTISAMPLE);
        ~RestoreMultisampling() { if (!enabled) glDisable(GL_MULTISAMPLE); }
    } restore;
    glEnable(GL_MULTISAMPLE);
    Render(alpha);
    models_->ResolveMultisampledViewport(target);
}

void ProjectSession::DrawScreenLayer(const Camera2D& camera) {
    ScreenCanvas screen(camera, shapes_, paths_, sprites_, text_, images_, fonts_);
    project_->DrawScreen(*world_, screen);
    screen.FlushLayer();
    if (auto* hud = world_->Registry().ctx().find<Hud>()) hud->Draw(screen);
}

void ProjectSession::DrawLightingPass(double alpha, const TextSources& texts, const pxRect& view, LightingPass pass, const Camera2D& camera) {
    sprites_.SetLightingPass(pass);
    if (pass == LightingPass::Emission) {
        SubmitSpriteEmission(*world_, sprites_, images_, alpha, &texts, &view);
    } else {
        SubmitSpriteReceivers(*world_, sprites_, images_, alpha, &texts, &view);
    }
    sprites_.Flush(camera.MakeView());
    sprites_.SetLightingPass(LightingPass::Color);
    shapes_.SetLightingPass(pass);
    if (pass == LightingPass::Emission) {
        SubmitShapeEmission(*world_, shapes_, alpha, &view);
    } else {
        SubmitShapeReceivers(*world_, shapes_, alpha, &view);
    }
    shapes_.Flush(camera.MakeView());
    shapes_.SetLightingPass(LightingPass::Color);
}

ViewportCamera2D ProjectSession::ResolveCameraForViewport(CameraSelection2D selection, FramebufferSize size) const {
    auto fallback = camera_; fallback.SetViewport(size);
    return ResolveViewportCamera2D(*world_, fallback, selection);
}
Entity ProjectSession::PickViewport(CameraSelection2D selection, FramebufferSize size, pxPoint point, double tolerance) {
    const auto camera = ResolveCameraForViewport(selection, size).camera;
    const auto at = camera.ScreenToWorld(point);
    if (!std::isfinite(at.x) || !std::isfinite(at.y)) return {};
    double reach = tolerance / camera.Zoom();
    if (camera.TiltDegrees() != 0.0 && tolerance > 0.0) {
        // Estimate the world-space pick tolerance using the local pixel distances.
        const auto horizontal = camera.ScreenToWorld({point.x + 1.0, point.y}) - at;
        const auto vertical = camera.ScreenToWorld({point.x, point.y + 1.0}) - at;
        reach = tolerance * std::max(glm::length(horizontal), glm::length(vertical));
    }
    const auto entity = PickAt(*world_, at, reach, &images_, &fonts_);
    return entity == entt::null ? Entity{} : world_->Wrap(entity);
}

unsigned ProjectSession::RenderViewportToTarget(RenderTarget& target, FramebufferSize size,
    CameraSelection2D camera, EnvironmentSelection2D environment, double alpha, std::optional<ViewLighting2D> view) {
    const auto previousCamera = cameraSelection_;
    const auto previousEnvironment = environmentSelection_;
    const auto previousSize = camera_.Viewport();
    const auto previousView = viewOverride_;
    const auto previousFallbackReported = environmentFallbackReported_;
    GLint previousViewport[4]{};
    GLint previousDraw = 0, previousRead = 0;
    glGetIntegerv(GL_VIEWPORT, previousViewport);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &previousDraw);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &previousRead);
    if (view) { auto proposed = ReadPresentation2D(*world_); proposed.view = *view; if (auto problem = ValidatePresentation2D(proposed); !problem.empty()) throw std::invalid_argument(problem); }
    struct Restore {
        ProjectSession& owner; CameraSelection2D camera; EnvironmentSelection2D environment; FramebufferSize size;
        std::optional<ViewLighting2D>& targetView; std::optional<ViewLighting2D> previousView; bool& report; bool previousReport;
        GLint viewport[4]; GLint draw, read;
        ~Restore() {
            owner.SetViewportCamera(camera); owner.SetViewportEnvironment(environment); owner.GetCamera().SetViewport(size);
            targetView = previousView; report = previousReport;
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER, static_cast<GLuint>(draw));
            glBindFramebuffer(GL_READ_FRAMEBUFFER, static_cast<GLuint>(read));
            glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
        }
    } restore{*this, previousCamera, previousEnvironment, previousSize, viewOverride_, previousView,
        environmentFallbackReported_, previousFallbackReported,
        {previousViewport[0], previousViewport[1], previousViewport[2], previousViewport[3]}, previousDraw, previousRead};
    viewOverride_ = view;
    SetViewportCamera(camera); SetViewportEnvironment(environment); camera_.SetViewport(size);
    if (size.width <= 0 || size.height <= 0 || !ResizeSceneTarget(target, size, *world_)) return 0;
    RenderBoundTarget(target, alpha);
    return target.ColorTexture();
}

unsigned ProjectSession::RenderToTarget() {
    return RenderToTarget(Alpha());
}

unsigned ProjectSession::RenderToTarget(double alpha) {
    const FramebufferSize size = camera_.Viewport();
    if (size.width <= 0 || size.height <= 0 || !ResizeSceneTarget(target_, size, *world_)) {
        return 0;
    }
    try { RenderBoundTarget(target_, alpha); } catch (...) { RenderTarget::BindDefault(); throw; }
    RenderTarget::BindDefault();
    return target_.ColorTexture();
}

} // namespace pixie

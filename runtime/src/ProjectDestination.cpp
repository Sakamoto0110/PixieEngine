#include "pixie/runtime/ProjectSession.hpp"
#include "DestinationRuntime.hpp"

#include "pixie/core/Log.hpp"
#include "pixie/runtime/Checkpoint.hpp"
#include "pixie/runtime/Scene.hpp"

#include <algorithm>
#include <format>
#include <fstream>
#include <iterator>
#include <utility>

namespace pixie {
namespace {

std::optional<std::string> ReadDestinationText(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return std::nullopt;
    // Reading from iterators also gives the scene decoder an empty file to diagnose.
    try {
        return std::string(std::istreambuf_iterator<char>(input), {});
    } catch (const std::ios_base::failure&) {
        return std::nullopt;
    }
}

} // namespace

DestinationId ActiveDestination(const World& world) {
    const auto* state = world.Registry().ctx().find<detail::DestinationRuntime>();
    return state ? state->active : kWorldDestination;
}

DestinationTransition LatestDestinationTransition(const World& world) {
    const auto* state = world.Registry().ctx().find<detail::DestinationRuntime>();
    return state ? DestinationTransition{state->status, state->requested, state->diagnostic, state->arrival} : DestinationTransition{};
}

DestinationRequest RequestDestination(World& world, DestinationId id) {
    return RequestDestination(world, id, 0);
}

namespace {

DestinationRequest QueueDestination(World& world, DestinationId id, std::uint64_t arrival,
                                    std::optional<std::string> checkpoint) {
    auto* state = world.Registry().ctx().find<detail::DestinationRuntime>();
    if (!state || !state->acceptsRequests) return DestinationRequest::Unavailable;
    if (state->status == DestinationTransitionStatus::Pending) return DestinationRequest::Busy;
    if (!checkpoint && state->active == id) return DestinationRequest::AlreadyActive;
    state->restoringCheckpoint = checkpoint.has_value();
    state->payload = std::move(checkpoint);
    state->requested = id;
    state->arrival = arrival;
    state->status = DestinationTransitionStatus::Pending;
    state->diagnostic.clear();
    return DestinationRequest::Queued;
}

std::optional<std::string_view> BuildPayload(const World& world, bool restoringCheckpoint) {
    const auto* state = world.Registry().ctx().find<detail::DestinationRuntime>();
    if (!state || state->status != DestinationTransitionStatus::Completed ||
        state->restoringCheckpoint != restoringCheckpoint || !state->payload) return std::nullopt;
    return *state->payload;
}

} // namespace

DestinationRequest RequestDestination(World& world, DestinationId id, std::uint64_t arrival) {
    return QueueDestination(world, id, arrival, std::nullopt);
}

DestinationRequest RequestCheckpoint(World& world, Checkpoint checkpoint) {
    if (checkpoint.payload.size() > kMaxCheckpointPayloadBytes) return DestinationRequest::Unavailable;
    return QueueDestination(world, checkpoint.destination, 0, std::move(checkpoint.payload));
}

bool SetDestinationHandoff(World& world, std::string payload) {
    auto* state = world.Registry().ctx().find<detail::DestinationRuntime>();
    if (!state || !state->acceptsRequests || state->status != DestinationTransitionStatus::Pending ||
        state->restoringCheckpoint || payload.size() > kMaxCheckpointPayloadBytes) return false;
    state->payload = std::move(payload);
    return true;
}

std::optional<std::string_view> DestinationHandoff(const World& world) { return BuildPayload(world, false); }
std::optional<std::string_view> CheckpointPayload(const World& world) { return BuildPayload(world, true); }

void SetDestinationPreloadTargets(World& world, std::span<const DestinationId> targets) {
    auto* state = world.Registry().ctx().find<detail::DestinationRuntime>();
    if (!state) return;
    std::vector<DestinationId> unique;
    unique.reserve(targets.size());
    for (const auto target : targets) {
        if (target != state->active && std::ranges::find(unique, target) == unique.end()) unique.push_back(target);
    }
    state->preloadTargets = std::move(unique);
}

DestinationId ProjectSession::ActiveDestinationId() const {
    return world_ ? ActiveDestination(*world_) : kWorldDestination;
}

DestinationTransition ProjectSession::DestinationOutcome() const {
    return world_ ? LatestDestinationTransition(*world_) : DestinationTransition{};
}

bool ProjectSession::ReadDestination(const OpenedProject& project, DestinationId id, std::string& text) {
    const auto path = project.DestinationPath(id, error_);
    if (path.empty()) return false;
    if (auto content = ReadDestinationText(path); content && !content->empty()) {
        text = std::move(*content);
        return true;
    }
    error_ = std::format("could not read destination {:016x} ({})", id,
                         id == kWorldDestination ? project.file.startScene : project.file.FindDestination(id)->path);
    return false;
}

void ProjectSession::PreloadAdjacentDestinations() {
    const auto& scenes = opened_->file.independentScenes;
    std::vector<DestinationPreload> adjacent;
    auto preload = [&](DestinationId id) {
        const auto previous = std::ranges::find(destinationPreloads_, id, &DestinationPreload::id);
        if (previous != destinationPreloads_.end() && previous->text.valid()) {
            adjacent.push_back(std::move(*previous));
            return;
        }
        std::string problem;
        const auto path = opened_->DestinationPath(id, problem);
        if (path.empty()) return;
        std::error_code error;
        const auto modified = std::filesystem::last_write_time(path, error);
        if (error) return;
        const auto size = std::filesystem::file_size(path, error);
        if (error) return;
        try {
            adjacent.push_back({id, path, modified, size, std::async(std::launch::async, [path] {
                return ReadDestinationText(path);
            })});
        } catch (const std::system_error&) {
            // The normal on-demand path remains available if a worker cannot be started.
        }
    };
    const DestinationId active = ActiveDestinationId();
    const auto* state = world_->Registry().ctx().find<detail::DestinationRuntime>();
    if (state && state->preloadTargets) {
        for (const auto target : *state->preloadTargets) preload(target);
    } else if (active == kWorldDestination) {
        if (!scenes.empty()) preload(scenes.front().id);
    } else {
        const auto entry = std::ranges::find(scenes, active, &ProjectDestination::id);
        if (entry != scenes.end()) {
            preload(entry == scenes.begin() ? kWorldDestination : std::prev(entry)->id);
            if (const auto next = std::next(entry); next != scenes.end()) preload(next->id);
        }
    }
    // A future may still own an in-flight read. Keep obsolete reads until
    // they are ready so replacing the neighbor set cannot wait for file I/O.
    for (auto& previous : destinationPreloads_) {
        if (previous.text.valid() && previous.text.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            adjacent.push_back(std::move(previous));
    }
    destinationPreloads_ = std::move(adjacent);
}

bool ProjectSession::CreateDestination(std::string_view name, DestinationId& id) {
    return CreateDestination(name, SceneDimension::Legacy, id);
}

bool ProjectSession::CreateDestination(std::string_view name, SceneDimension dimension, DestinationId& id) {
    if (!opened_ || mode_ != SessionMode::Edit || !SupportsIndependentDestinations()) {
        error_ = "creating an independent destination requires a factory-qualified project in Edit";
        return false;
    }
    error_ = CreateProjectDestination(*opened_, name, dimension, id);
    return error_.empty();
}

bool ProjectSession::RenameDestination(DestinationId id, std::string_view name) {
    if (!opened_ || mode_ != SessionMode::Edit) {
        error_ = "renaming an independent destination requires an open project in Edit";
        return false;
    }
    error_ = RenameProjectDestination(*opened_, id, name);
    return error_.empty();
}

void ProjectSession::ResetDestinationViewport() {
    if (ViewportCameraSelection().kind != CameraSelectionKind2D::Gameplay) SetViewportCamera({});
    SetViewportEnvironment({});
}

bool ProjectSession::SelectDestination(DestinationId id) {
    if (!opened_ || mode_ != SessionMode::Edit || !world_) {
        error_ = "selecting an authoring destination requires an open project in Edit";
        return false;
    }
    if (id == ActiveDestinationId()) {
        error_.clear();
        return true;
    }
    if (unsaved_) {
        error_ = "save the current authoring destination before switching";
        return false;
    }
    std::string text;
    if (!ReadDestination(*opened_, id, text) || !BuildDestination(true, text, id, {}, nullptr, true)) return false;
    savedScene_.swap(text);
    sceneText_.clear();
    ResetDestinationViewport();
    input_.ResetControls();
    stepper_.Drop();
    return true;
}

bool ProjectSession::PlayIndependentProject() {
    std::string text;
    if (!ReadDestination(*opened_, kWorldDestination, text)) return false;
    auto retained = std::make_unique<RetainedEdit>();
    retained->camera = camera_;
    retained->cameraSelection = cameraSelection_;
    retained->environment = environmentSelection_;
    retained->previewDirty = authoringPreviewDirty_;
    if (!BuildDestination(true, text, kWorldDestination, {}, nullptr, true, retained.get())) return false;
    retainedEdit_ = std::move(retained);
    mode_ = SessionMode::Play;
    paused_ = false;
    PreloadAdjacentDestinations();
    ResetDestinationViewport();
    input_.ResetControls();
    stepper_.Drop();
    return true;
}

bool ProjectSession::RestoreRetainedEdit() {
    auto retained = std::move(retainedEdit_);
    world_.swap(retained->world);
    types_.Swap(retained->types);
    project_.swap(retained->project);
    camera_ = retained->camera;
    SetViewportCamera(retained->cameraSelection);
    SetViewportEnvironment(retained->environment);
    authoringPreviewDirty_ = retained->previewDirty;
    images_.SetAnimationTime(world_->Elapsed());
    mode_ = SessionMode::Edit;
    audio_.Reset();
    destinationPreloads_.clear();
    input_.ResetControls();
    stepper_.Drop();
    ++worldRevision_;
    error_.clear();
    return true;
}

void ProjectSession::FinishDestinationRequest() {
    auto* state = world_->Registry().ctx().find<detail::DestinationRuntime>();
    if (!state || state->status != DestinationTransitionStatus::Pending) return;
    const DestinationId id = state->requested;
    std::string text;
    const auto preloaded = std::ranges::find(destinationPreloads_, id, &DestinationPreload::id);
    if (preloaded != destinationPreloads_.end() && preloaded->text.valid()) {
        if (preloaded->text.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
        std::error_code changed;
        std::string problem;
        const auto path = opened_->DestinationPath(id, problem);
        if (path == preloaded->path && std::filesystem::last_write_time(path, changed) == preloaded->modified && !changed
            && std::filesystem::file_size(path, changed) == preloaded->size && !changed) {
            if (auto content = preloaded->text.get()) text = std::move(*content);
        }
    }
    const bool preloadedText = !text.empty();
    const auto started = std::chrono::steady_clock::now();
    SceneBuildTimings timings;
    const DestinationTransition completed{DestinationTransitionStatus::Completed, id, {}, state->arrival};
    const std::optional<std::string_view> payload = state->payload ? std::optional<std::string_view>(*state->payload) : std::nullopt;
    if ((preloadedText || ReadDestination(*opened_, id, text)) &&
        BuildDestination(true, text, id, completed, &timings, true, nullptr, payload, state->restoringCheckpoint)) {
        const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        LogInfo(std::format("Destination {:016x}: {} scene, {:.3f} ms ready, {:.3f} ms publication",
            id, preloadedText ? "preloaded" : "on-demand", elapsed, timings.publicationMilliseconds));
        PreloadAdjacentDestinations();
        ResetDestinationViewport();
        input_.ResetControls();
        return;
    }
    state->status = DestinationTransitionStatus::Refused;
    state->payload.reset();
    state->diagnostic = std::format("destination {:016x} refused: {}", id, error_);
    LogWarning(state->diagnostic);
}

} // namespace pixie

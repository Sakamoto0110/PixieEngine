#include "pixie/runtime/ProjectSession.hpp"
#include "DestinationRuntime.hpp"

#include "pixie/core/Log.hpp"

#include <format>
#include <fstream>
#include <sstream>

namespace pixie {

DestinationId ActiveDestination(const World& world) {
    const auto* state = world.Registry().ctx().find<detail::DestinationRuntime>();
    return state ? state->active : kWorldDestination;
}

DestinationTransition LatestDestinationTransition(const World& world) {
    const auto* state = world.Registry().ctx().find<detail::DestinationRuntime>();
    return state ? DestinationTransition{state->status, state->requested, state->diagnostic} : DestinationTransition{};
}

DestinationRequest RequestDestination(World& world, DestinationId id) {
    auto* state = world.Registry().ctx().find<detail::DestinationRuntime>();
    if (!state || !state->acceptsRequests) return DestinationRequest::Unavailable;
    if (state->status == DestinationTransitionStatus::Pending) return DestinationRequest::Busy;
    if (state->active == id) return DestinationRequest::AlreadyActive;
    state->requested = id;
    state->status = DestinationTransitionStatus::Pending;
    state->diagnostic.clear();
    return DestinationRequest::Queued;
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
    std::ifstream in(path, std::ios::binary);
    if (in) {
        std::ostringstream content;
        content << in.rdbuf();
        if (in && content) {
            text = std::move(content).str();
            return true;
        }
    }
    error_ = std::format("could not read destination {:016x} ({})", id,
                         id == kWorldDestination ? project.file.startScene : project.file.FindDestination(id)->path);
    return false;
}

bool ProjectSession::CreateDestination(std::string_view name, DestinationId& id) {
    if (!opened_ || mode_ != SessionMode::Edit || !SupportsIndependentDestinations()) {
        error_ = "creating an independent destination requires a factory-qualified project in Edit";
        return false;
    }
    error_ = CreateProjectDestination(*opened_, name, id);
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
    sceneText_.swap(text);
    SetViewportCamera({});
    SetViewportEnvironment({});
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
    SetViewportCamera({});
    SetViewportEnvironment({});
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
    const DestinationTransition completed{DestinationTransitionStatus::Completed, id, {}};
    if (ReadDestination(*opened_, id, text) && BuildDestination(true, text, id, completed, nullptr, true)) {
        SetViewportCamera({});
        SetViewportEnvironment({});
        input_.ResetControls();
        return;
    }
    state->status = DestinationTransitionStatus::Refused;
    state->diagnostic = std::format("destination {:016x} refused: {}", id, error_);
    LogWarning(state->diagnostic);
}

} // namespace pixie

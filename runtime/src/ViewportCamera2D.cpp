#include "pixie/runtime/ViewportCamera2D.hpp"
#include "CameraFollow2DInternal.hpp"
#include "pixie/runtime/CameraBounds2D.hpp"
#include "pixie/runtime/GameplayCamera.hpp"
#include "pixie/runtime/Scene.hpp"
#include "pixie/runtime/Transform2D.hpp"
#include <cmath>

namespace pixie {
namespace {

CameraSelection2D ResolveGameplaySelection(const World& world) {
    const auto choice = GetGameplayCamera(world);
    switch (choice.kind) {
    case GameplayCameraKind::Defaults: return {CameraSelectionKind2D::Defaults, 0, choice.scene};
    case GameplayCameraKind::Entity: return {CameraSelectionKind2D::Entity, choice.entity, choice.scene};
    case GameplayCameraKind::Free: return {};
    }
    return {};
}

} // namespace

ViewportCamera2D ResolveViewportCamera2D(const World& world, const Camera2D& fallback, CameraSelection2D selection) {
    if (selection.kind == CameraSelectionKind2D::Gameplay) selection = ResolveGameplaySelection(world);
    ViewportCamera2D result; result.camera = fallback;
    if (selection.kind == CameraSelectionKind2D::Free) return result;
    const auto camera = [&](std::uint64_t id, CameraResolutionKind2D kind) {
        if (!id) return false;
        for (const auto [entity, authored, sceneId, transform] :
             world.Registry().view<const CameraComponent2D, const SceneId, const Transform2D>().each()) {
            if (sceneId.value != id) continue;
            const auto center = detail::CameraFollowCenter2D(world, entity).value_or(transform.position);
            const auto* tilt = world.Registry().try_get<const CameraTilt2D>(entity);
            if (!authored.enabled || !std::isfinite(authored.zoom) || authored.zoom < Camera2D::kMinZoom || authored.zoom > Camera2D::kMaxZoom ||
                !std::isfinite(center.x) || !std::isfinite(center.y) ||
                !result.camera.SetTiltDegrees(tilt ? tilt->degrees : 0.0)) break;
            result.camera.SetCenter(center);
            result.camera.SetZoom(authored.zoom);
            if (const auto* bounds = world.Registry().try_get<const CameraBounds2D>(entity)) {
                result.camera.ConstrainTo(bounds->minimum, bounds->maximum);
            }
            result.kind = kind; result.entity = id; return true;
        }
        result.diagnostic = "selected camera is missing, disabled or invalid; using the next fallback";
        return false;
    };
    if (selection.kind == CameraSelectionKind2D::Entity && camera(selection.entity, CameraResolutionKind2D::Entity)) return result;
    if (selection.scene.value) {
        bool found = false;
        for (const auto& scope : world.Scopes()) {
            if (scope.id != selection.scene) continue;
            found = true;
            if (camera(scope.camera, CameraResolutionKind2D::SceneDefault)) return result;
        }
        if (!found) result.diagnostic = "camera Scene was removed; using World or free camera";
    }
    if (world.Presentation()) camera(world.Presentation()->camera, CameraResolutionKind2D::WorldDefault);
    return result;
}
} // namespace pixie

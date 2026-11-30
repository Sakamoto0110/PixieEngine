#include "pixie/render/2d/Camera2D.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>

namespace pixie {
namespace {

struct GroundProjection {
    double verticalScale = 1.0;
    double depthPerPixel = 0.0;
};

GroundProjection ProjectGround(double tiltDegrees, double halfHeight) {
    if (tiltDegrees == 0 || halfHeight <= 0) return {};
    // A 40-degree vertical field of view keeps the horizon above the viewport at every supported tilt.
    static const double fieldOfViewScale = std::tan(20.0 * std::numbers::pi / 180.0);
    const double angle = tiltDegrees * std::numbers::pi / 180.0;
    return {std::cos(angle), std::sin(angle) * fieldOfViewScale / halfHeight};
}

bool Finite(pxPoint point) { return std::isfinite(point.x) && std::isfinite(point.y); }

pxPoint Unprojectable() {
    const double infinity = std::numeric_limits<double>::infinity();
    return {infinity, infinity};
}

} // namespace

void Camera2D::SetZoom(double zoom) {
    zoom_ = std::clamp(zoom, kMinZoom, kMaxZoom);
}

bool Camera2D::SetTiltDegrees(double degrees) {
    if (!std::isfinite(degrees) || degrees < 0 || degrees > kMaxTiltDegrees) return false;
    tiltDegrees_ = degrees;
    return true;
}

pxVec2 Camera2D::HalfViewport() const {
    return pxVec2(viewport_.width, viewport_.height) * 0.5;
}

pxPoint Camera2D::ScreenToWorld(pxPoint screen) const {
    const auto half = HalfViewport();
    const pxVec2 fromMiddle = pxToVec2(screen) - half;
    if (tiltDegrees_ != 0.0) {
        const auto ground = ProjectGround(tiltDegrees_, half.y);
        const double denominator = ground.verticalScale + ground.depthPerPixel * fromMiddle.y;
        if (!(denominator > 0.0)) return Unprojectable();
        return center_ + pxVec2(fromMiddle.x * ground.verticalScale, fromMiddle.y) / (zoom_ * denominator);
    }
    return center_ + fromMiddle / zoom_;
}

pxPoint Camera2D::WorldToScreen(pxPoint world) const {
    const pxVec2 fromCenter = world - center_;
    const auto half = HalfViewport();
    if (tiltDegrees_ != 0.0) {
        const auto ground = ProjectGround(tiltDegrees_, half.y);
        const pxVec2 scaled = fromCenter * zoom_;
        const double depth = 1.0 - ground.depthPerPixel * scaled.y;
        if (!(depth > 0.0)) return Unprojectable();
        return pxToPoint(pxVec2(scaled.x, scaled.y * ground.verticalScale) / depth + half);
    }
    return pxToPoint(fromCenter * zoom_ + half);
}

void Camera2D::Pan(pxVec2 screenDelta) {
    if (tiltDegrees_ != 0.0) {
        PanAt(pxToPoint(HalfViewport()), screenDelta);
        return;
    }
    center_ = center_ - screenDelta / zoom_;
}

void Camera2D::PanAt(pxPoint screenStart, pxVec2 screenDelta) {
    if (tiltDegrees_ == 0.0) {
        Pan(screenDelta);
        return;
    }
    const auto from = ScreenToWorld(screenStart);
    const auto to = ScreenToWorld(screenStart + screenDelta);
    if (Finite(from) && Finite(to)) center_ = center_ + (from - to);
}

void Camera2D::ZoomAt(pxPoint screen, double factor) {
    const pxPoint anchor = ScreenToWorld(screen);
    if (tiltDegrees_ != 0.0 && !Finite(anchor)) return;
    SetZoom(zoom_ * factor);
    // Move the center so that the anchor maps back to the same screen point.
    center_ = center_ + (anchor - ScreenToWorld(screen));
}

pxRect Camera2D::VisibleWorld() const {
    const pxPoint topLeft = ScreenToWorld(pxPoint(0.0, 0.0));
    if (tiltDegrees_ != 0.0 && viewport_.width > 0 && viewport_.height > 0) {
        const auto bottomRight = ScreenToWorld({static_cast<double>(viewport_.width), static_cast<double>(viewport_.height)});
        // The upper edge is farther from the camera and spans more world units.
        return {topLeft.x, topLeft.y, 2.0 * (center_.x - topLeft.x), bottomRight.y - topLeft.y};
    }
    return pxRect(topLeft.x, topLeft.y, viewport_.width / zoom_, viewport_.height / zoom_);
}

bool Camera2D::ConstrainTo(pxPoint minimum, pxPoint maximum) {
    if (!std::isfinite(minimum.x) || !std::isfinite(minimum.y) || !std::isfinite(maximum.x) ||
        !std::isfinite(maximum.y) || minimum.x >= maximum.x || minimum.y >= maximum.y ||
        !std::isfinite(center_.x) || !std::isfinite(center_.y) || !std::isfinite(zoom_) ||
        viewport_.width <= 0 || viewport_.height <= 0) {
        return false;
    }

    const auto half = HalfViewport() / zoom_;
    pxVec2 before = half;
    pxVec2 after = half;
    if (tiltDegrees_ != 0.0) {
        auto atOrigin = *this;
        atOrigin.SetCenter({});
        const auto footprint = atOrigin.VisibleWorld();
        before = {-footprint.x, -footprint.y};
        after = {footprint.Right(), footprint.Bottom()};
    }
    const auto constrainAxis = [](double center, double low, double high, double nearReach, double farReach) {
        const double first = low + nearReach;
        const double last = high - farReach;
        return first <= last ? std::clamp(center, first, last) : std::midpoint(low, high) + (nearReach - farReach) * 0.5;
    };
    center_ = {constrainAxis(center_.x, minimum.x, maximum.x, before.x, after.x),
               constrainAxis(center_.y, minimum.y, maximum.y, before.y, after.y)};
    return true;
}

View Camera2D::MakeView() const {
    const pxVec2 half = HalfViewport();
    const auto ground = ProjectGround(tiltDegrees_, half.y);
    pxMat4 projection(1.0);
    projection[0][0] = half.x > 0.0 ? zoom_ / half.x : 0.0;
    projection[1][1] = half.y > 0.0 ? -zoom_ / half.y * ground.verticalScale : 0.0;
    // All world draws remain on Z = 0. Varying homogeneous W gives the plane perspective.
    projection[1][3] = -zoom_ * ground.depthPerPixel;
    pxMat4 view(1.0);
    view[3][0] = -center_.x;
    view[3][1] = -center_.y;
    return View(view, projection, viewport_);
}

pxMat4f Camera2D::ViewProjection() const {
    return pxMat4f(MakeView().ViewProjection());
}

} // namespace pixie

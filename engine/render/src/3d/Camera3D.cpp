#include "pixie/render/3d/Camera3D.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>

namespace pixie {
namespace {

bool ValidClips(double nearClip, double farClip) {
    return std::isfinite(nearClip) && std::isfinite(farClip) && nearClip > 0 && farClip > nearClip;
}

} // namespace

bool Camera3D::LookAt(pxVec3 position, pxVec3 target, pxVec3 upHint) {
    if (!IsFinite3D(position) || !IsFinite3D(target) || !IsFinite3D(upHint)) return false;
    const auto direction = target - position;
    const double length = glm::length(direction);
    if (!std::isfinite(length) || length <= 0) return false;

    const auto forward = direction / length;
    auto right = glm::cross(forward, upHint);
    const double rightLength = glm::length(right);
    if (!std::isfinite(rightLength) || rightLength <= 1e-10) {
        const pxVec3 reference = std::abs(forward.y) < 0.9 ? pxVec3(0, 1, 0) : pxVec3(0, 0, -1);
        right = glm::cross(forward, reference);
    }
    position_ = position;
    forward_ = forward;
    up_ = glm::cross(glm::normalize(right), forward);
    return true;
}

bool Camera3D::SetPerspective(double verticalFovDegrees, double nearClip, double farClip) {
    if (!std::isfinite(verticalFovDegrees) || verticalFovDegrees <= 0 || verticalFovDegrees >= 180 ||
        !ValidClips(nearClip, farClip)) return false;
    verticalMeasure_ = verticalFovDegrees;
    near_ = nearClip;
    far_ = farClip;
    perspective_ = true;
    return true;
}

bool Camera3D::SetOrthographic(double viewHeight, double nearClip, double farClip) {
    if (!std::isfinite(viewHeight) || viewHeight <= 0 || !ValidClips(nearClip, farClip)) return false;
    verticalMeasure_ = viewHeight;
    near_ = nearClip;
    far_ = farClip;
    perspective_ = false;
    return true;
}

View Camera3D::MakeView() const {
    const double aspect = viewport_.width > 0 && viewport_.height > 0
        ? static_cast<double>(viewport_.width) / viewport_.height : 1.0;
    const double halfHeight = verticalMeasure_ * 0.5;
    const double halfWidth = halfHeight * aspect;
    const auto projection = perspective_
        ? glm::perspectiveRH_NO(glm::radians(verticalMeasure_), aspect, near_, far_)
        : glm::orthoRH_NO(-halfWidth, halfWidth, -halfHeight, halfHeight, near_, far_);
    const auto right = glm::cross(forward_, up_);
    const pxMat4 view{
        pxVec4(right.x, up_.x, -forward_.x, 0),
        pxVec4(right.y, up_.y, -forward_.y, 0),
        pxVec4(right.z, up_.z, -forward_.z, 0),
        pxVec4(-glm::dot(right, position_), -glm::dot(up_, position_), glm::dot(forward_, position_), 1)};
    return {view, projection, viewport_};
}

std::optional<ScreenProjection3D> Camera3D::WorldToScreen(pxVec3 point) const {
    if (viewport_.width <= 0 || viewport_.height <= 0 || !IsFinite3D(point)) return std::nullopt;
    if (glm::dot(point - position_, forward_) <= 0) return std::nullopt;
    const auto clip = MakeView().ViewProjection() * pxVec4(point, 1);
    if (!(clip.w > 0)) return std::nullopt;
    const auto ndc = pxVec3(clip) / clip.w;
    if (!IsFinite3D(ndc)) return std::nullopt;
    return ScreenProjection3D{
        {(ndc.x + 1) * viewport_.width * 0.5, (1 - ndc.y) * viewport_.height * 0.5},
        (ndc.z + 1) * 0.5
    };
}

std::optional<Ray3D> Camera3D::ScreenRay(pxPoint pixel) const {
    if (viewport_.width <= 0 || viewport_.height <= 0 || !std::isfinite(pixel.x) || !std::isfinite(pixel.y)) {
        return std::nullopt;
    }
    const double x = 2 * pixel.x / viewport_.width - 1;
    const double y = 1 - 2 * pixel.y / viewport_.height;
    const auto inverse = glm::inverse(MakeView().ViewProjection());
    const auto nearPoint = inverse * pxVec4(x, y, -1, 1);
    const auto farPoint = inverse * pxVec4(x, y, 1, 1);
    if (nearPoint.w == 0 || farPoint.w == 0) return std::nullopt;
    const pxVec3 origin = perspective_ ? position_ : pxVec3(nearPoint) / nearPoint.w;
    const pxVec3 direction = pxVec3(farPoint) / farPoint.w - origin;
    const double length = glm::length(direction);
    if (!IsFinite3D(origin) || !std::isfinite(length) || length <= 0) return std::nullopt;
    return Ray3D{origin, direction / length};
}

} // namespace pixie

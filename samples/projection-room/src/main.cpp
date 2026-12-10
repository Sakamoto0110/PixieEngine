#include "RoomRenderer.hpp"

#include "pixie/app/Run.hpp"
#include "pixie/app/RunOptions.hpp"
#include "pixie/runtime/CameraFollow3D.hpp"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace projection_room {
namespace {

using namespace pixie;

constexpr pxVec3 kOverhead(0, 14.5, 0);
constexpr pxVec3 kAngle(0, 10.3, 10.3);
constexpr double kMovementSpeed = 3.45;

bool ParseSwitch(std::string_view text, bool& option) {
    if (text != "on" && text != "off") return false;
    option = text == "on";
    return true;
}

class RoomApp final : public App {
public:
    RoomApp(bool particleLights, Pov pov, bool verify)
        : initialParticleLights_(particleLights), verify_(verify), pov_(pov) {
        Reset();
    }

    bool Start(Window& window) override {
        window_ = &window;
        SetCursorCapture(pov_ == Pov::FirstPerson && !verify_);
        return room_->IsValid() && renderer_.Create();
    }

    void Stop() override {
        SetCursorCapture(false);
        renderer_.Destroy();
    }

    void Update(const FrameTime& time, const Input& input) override {
        if (verify_) return;

        previousPlayer_ = room_->Position();
        previousFocus_ = followCamera_.Position() - kOverhead;
        if (input.WasPressed(Key::R)) Reset();
        if (input.WasPressed(Key::P)) SetPov(static_cast<Pov>((static_cast<unsigned>(pov_) + 1) % 3));
        if (input.WasPressed(Key::Num1)) SetPov(Pov::Overhead);
        if (input.WasPressed(Key::Num2)) SetPov(Pov::Angled);
        if (input.WasPressed(Key::Num3)) SetPov(Pov::FirstPerson);
        if (input.WasPressed(Key::L)) room_->ToggleLamp();
        if (input.WasPressed(Key::T)) room_->ToggleParticleLights();
        if (pov_ != Pov::FirstPerson && input.Scroll().y != 0) {
            auto& zoom = pov_ == Pov::Overhead ? overheadZoom_ : angledZoom_;
            zoom = std::clamp(zoom * std::exp(std::clamp(input.Scroll().y, -8.0, 8.0) * 0.13), 0.60, 2.15);
        }

        bool click = input.WasPressed(MouseButton::Left);
        if (pov_ == Pov::FirstPerson) {
            if (input.WasPressed(Key::Escape)) SetCursorCapture(false);
            if (click && !cursorCaptured_) {
                SetCursorCapture(true);
                click = false;
            }
            if (cursorCaptured_ && !ignoreLook_) {
                const auto delta = input.CursorMoved();
                viewYaw_ = std::remainder(viewYaw_ + delta.x * 0.0028, 2.0 * std::numbers::pi);
                viewPitch_ = std::clamp(viewPitch_ - delta.y * 0.0028, -1.25, 1.25);
            }
            ignoreLook_ = false;
            room_->SetFacing(viewYaw_);
        }

        const auto held = [&](Key key, Key alternative) {
            return input.IsDown(key) || input.IsDown(alternative) ? 1.0 : 0.0;
        };
        const double horizontal = held(Key::D, Key::Right) - held(Key::A, Key::Left);
        const double vertical = held(Key::W, Key::Up) - held(Key::S, Key::Down);
        const double axis = pov_ == Pov::FirstPerson ? viewYaw_ : 0;
        auto movement = Forward(axis) * vertical + Right(axis) * horizontal;
        const double speed = glm::length(movement);
        if (speed > 0) {
            if (pov_ != Pov::FirstPerson) room_->SetFacing(std::atan2(movement.x, -movement.z));
            movement *= kMovementSpeed / speed;
        }

        const bool lampAim = input.IsDown(Key::Q);
        const auto size = window_->GetFramebufferSize();
        const auto camera = Camera(size, room_->Position(), previousFocus_);
        const auto pointer = pov_ == Pov::FirstPerson
            ? pxPoint(size.width * 0.5, size.height * 0.5) : input.Cursor();
        bool activated = false;
        if (const auto ray = camera.ScreenRay(pointer)) {
            const auto hit = room_->Collision().Raycast(*ray, 50);
            const auto target = hit ? hit->position : ray->origin + ray->direction * 16.0;
            room_->AimArm(lampAim, target - room_->Pose(lampAim, room_->Position()).wrist);
            if (pov_ != Pov::FirstPerson && speed == 0 && !room_->IsHolding()) {
                room_->TurnTowardAim(lampAim, time.delta);
            }
            if (click) activated = room_->Click(*ray, pov_ == Pov::FirstPerson);
        }
        if (!activated && input.WasPressed(Key::E)) room_->Interact();
        if (input.WasPressed(Key::G)) room_->GrabOrDrop();
        const int lampNudge = static_cast<int>(input.IsDown(Key::X)) - static_cast<int>(input.IsDown(Key::Z));
        if (lampNudge != 0) room_->AdjustLamp(lampNudge * time.delta * 2.0);
        room_->Step(movement, time.delta);
        if (pov_ != Pov::Overhead && input.WasPressed(MouseButton::Right)) room_->Fire();

        follower_.Update(followCamera_, room_->Position(), time.delta);
    }

    void Render(const FrameTime& time, const Input&) override {
        const auto size = window_->GetFramebufferSize();
        if (size.width <= 0 || size.height <= 0) return;
        const auto player = glm::mix(previousPlayer_, room_->Position(), time.alpha);
        const auto focus = glm::mix(previousFocus_, followCamera_.Position() - kOverhead, time.alpha);
        const auto camera = Camera(size, player, focus);
        if (verify_) {
            if (!verification_) {
                verification_ = renderer_.VerifyLighting(*room_, camera, pov_);
                window_->Close();
            }
            return;
        }
        if (renderer_.Draw(*room_, camera, player, pov_, room_->ParticleLightsOn(), true)) {
            renderer_.DrawHud(*room_, size, pov_);
        }
    }

    bool LightingPassed() const { return verification_.value_or(false); }

private:
    Camera3D Camera(FramebufferSize size, pxVec3 player, pxVec3 focus) const {
        Camera3D camera;
        camera.SetViewport(size);
        if (pov_ == Pov::FirstPerson) {
            const auto eye = player + pxVec3(0, 0.66, 0) + Forward(viewYaw_) * 0.15;
            camera.SetPerspective(66, 0.045, 80);
            camera.LookAt(eye, eye + Forward(viewYaw_, viewPitch_));
        } else if (pov_ == Pov::Overhead) {
            camera.SetPerspective(52, 0.1, 80);
            camera.LookAt(focus + kOverhead / overheadZoom_, focus);
        } else {
            camera.SetOrthographic(10.8 / angledZoom_, 0.1, 80);
            camera.LookAt(focus + kAngle, focus);
        }
        return camera;
    }

    void SetCursorCapture(bool captured) {
        if (!window_ || cursorCaptured_ == captured) return;
        cursorCaptured_ = captured;
        glfwSetInputMode(window_->Handle(), GLFW_CURSOR, captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL);
        ignoreLook_ = true;
    }

    void SetPov(Pov pov) {
        if (pov == pov_) return;
        pov_ = pov;
        if (pov_ == Pov::FirstPerson) {
            viewYaw_ = room_->Facing();
            viewPitch_ = -0.14;
        }
        SetCursorCapture(pov_ == Pov::FirstPerson);
    }

    void Reset() {
        room_.emplace(initialParticleLights_);
        follower_.smoothing.halfLifeSeconds = 0.16;
        follower_.eyeOffset = kOverhead;
        follower_.Reset();
        follower_.Update(followCamera_, room_->Position(), 0);
        previousPlayer_ = room_->Position();
        previousFocus_ = previousPlayer_;
        viewYaw_ = 0;
        viewPitch_ = -0.14;
    }

    Window* window_ = nullptr;
    bool initialParticleLights_;
    bool verify_;
    Pov pov_;
    RoomRenderer renderer_;
    std::optional<Room> room_;
    CameraFollow3D follower_;
    Camera3D followCamera_;
    pxVec3 previousPlayer_{0.0};
    pxVec3 previousFocus_{0.0};
    double overheadZoom_ = 1.0;
    double angledZoom_ = 1.0;
    double viewYaw_ = 0;
    double viewPitch_ = -0.14;
    bool cursorCaptured_ = false;
    bool ignoreLook_ = false;
    std::optional<bool> verification_;
};

} // namespace
} // namespace projection_room

int main(int argc, char** argv) {
    using namespace projection_room;
    pixie::RunConfig config;
    config.title = "Projection Room 3D";
    config.width = 1280;
    config.height = 800;
    Pov pov = Pov::Overhead;
    bool particleLights = true;
    bool simulation = false;
    bool lighting = false;
    const std::array options{
        pixie::RunOption{"--pov", "overhead|angled|first-person", "starting view",
            [&](std::string_view text) {
                if (text == "overhead") pov = Pov::Overhead;
                else if (text == "angled") pov = Pov::Angled;
                else if (text == "first-person") pov = Pov::FirstPerson;
                else return false;
                return true;
            }},
        pixie::RunOption{"--overhead", "on|off", "start directly above the operator or use the angled view",
            [&](std::string_view text) {
                bool overhead = true;
                if (!ParseSwitch(text, overhead)) return false;
                pov = overhead ? Pov::Overhead : Pov::Angled;
                return true;
            }},
        pixie::RunOption{"--particle-lights", "on|off", "enable point lights from sparks",
            [&](std::string_view text) { return ParseSwitch(text, particleLights); }},
        pixie::RunOption{"--self-test", "on|off", "verify physics and interactions without a window",
            [&](std::string_view text) { return ParseSwitch(text, simulation); }},
        pixie::RunOption{"--verify-lighting", "on|off", "compare light and shadow pixels in the chosen view",
            [&](std::string_view text) { return ParseSwitch(text, lighting); }},
#ifdef PIXIE_DEVELOPMENT
        pixie::RunOption{"--hidden", "on|off", "create a hidden window for capture",
            [&](std::string_view text) { return ParseSwitch(text, config.hidden); }},
#endif
    };
    if (!pixie::ParseRunOptions(argc, argv, "projection-room", config, options)) return 2;
    if (simulation) return Room::VerifySimulation() ? 0 : 1;
    if (lighting) {
        config.width = 640;
        config.height = 400;
        config.vsync = false;
        config.quitAfterSeconds = 5;
#ifdef PIXIE_DEVELOPMENT
        config.hidden = true;
#endif
    }
    RoomApp app(particleLights, pov, lighting);
    const int status = pixie::Run(app, config);
    if (status == 0 && lighting && !app.LightingPassed()) return 1;
    return status;
}

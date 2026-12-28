#include "Check.hpp"
#include "pixie/app/Run.hpp"
#include "pixie/render/gl/Gl.hpp"
#include "pixie/core/Telemetry.hpp"

#include <GLFW/glfw3.h>
#include <array>
#include <chrono>

namespace {
using Clock = std::chrono::steady_clock;

void Key(GLFWwindow* window, int key, int action, int modifiers = 0) {
    const auto callback = glfwSetKeyCallback(window, nullptr);
    glfwSetKeyCallback(window, callback);
    CHECK(callback != nullptr);
    if (callback) callback(window, key, 0, action, modifiers);
}

void Character(GLFWwindow* window, unsigned int character) {
    const auto callback = glfwSetCharCallback(window, nullptr);
    glfwSetCharCallback(window, callback);
    CHECK(callback != nullptr);
    if (callback) callback(window, character);
}

void Chord(GLFWwindow* window) {
    Key(window, GLFW_KEY_F3, GLFW_PRESS);
    Key(window, GLFW_KEY_C, GLFW_PRESS);
    Character(window, 'c');
    Key(window, GLFW_KEY_C, GLFW_RELEASE);
    Key(window, GLFW_KEY_F3, GLFW_RELEASE);
}

void Command(GLFWwindow* window, const char* command) {
    for (const unsigned char* character = reinterpret_cast<const unsigned char*>(command); *character; ++character) {
        Character(window, *character);
    }
    Key(window, GLFW_KEY_ENTER, GLFW_PRESS);
    Key(window, GLFW_KEY_ENTER, GLFW_RELEASE);
}

class DebugPlayer : public pixie::App {
public:
    bool Start(pixie::Window&) override {
        start_ = Clock::now();
        phaseStart_ = start_;
        return true;
    }
    void Update(const pixie::FrameTime&, const pixie::Input&) override { ++updates_; }
    void Render(const pixie::FrameTime&, const pixie::Input& input) override {
        auto* window = glfwGetCurrentContext();
        glClearColor(0.05f, 0.12f, 0.18f, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        if (!injected_) {
            // Exercise the callbacks installed by Run, including cancelling an already held key.
            Key(window, GLFW_KEY_A, GLFW_PRESS);
            CHECK(input.IsDown(pixie::Key::A));
            Chord(window);
            CHECK(!input.IsDown(pixie::Key::A) && input.WasReleased(pixie::Key::A));
            Key(window, GLFW_KEY_B, GLFW_PRESS);
            const auto mouse = glfwSetMouseButtonCallback(window, nullptr);
            glfwSetMouseButtonCallback(window, mouse);
            if (mouse) mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
            const auto scroll = glfwSetScrollCallback(window, nullptr);
            glfwSetScrollCallback(window, scroll);
            if (scroll) scroll(window, 0, 5);
            const auto cursor = glfwSetCursorPosCallback(window, nullptr);
            glfwSetCursorPosCallback(window, cursor);
            if (cursor) cursor(window, 120, 70);
            CHECK(!input.IsDown(pixie::Key::B) && !input.WasPressed(pixie::Key::C));
            CHECK(!input.IsDown(pixie::MouseButton::Left) && input.Scroll() == pxVec2(0.0));
            CHECK(input.CursorMoved() == pxVec2(0.0));
            Command(window, "-vsync false");
            Command(window, "-fps-cap true 30");
            Key(window, GLFW_KEY_ESCAPE, GLFW_PRESS);
            CHECK(!input.WasPressed(pixie::Key::Escape));
            Key(window, GLFW_KEY_B, GLFW_REPEAT);
            CHECK(!input.IsDown(pixie::Key::B));
            Key(window, GLFW_KEY_B, GLFW_RELEASE);
            Key(window, GLFW_KEY_B, GLFW_PRESS);
            CHECK(input.WasPressed(pixie::Key::B));
            Key(window, GLFW_KEY_B, GLFW_RELEASE);
            Key(window, GLFW_KEY_F3, GLFW_PRESS);
            Key(window, GLFW_KEY_F3, GLFW_RELEASE);
            injected_ = true;
            phaseStart_ = Clock::now();
            return;
        }
        ++frames_;
        const double elapsed = std::chrono::duration<double>(Clock::now() - phaseStart_).count();
        if (elapsed < 0.8) return;
        const double fps = frames_ / elapsed;
        std::fprintf(stderr, "[rates] phase=%d mode=%s fps=%.1f updates=%d\n", phase_, names_[phase_], fps, updates_);
        if (phase_ == 0) CHECK(fps <= 40);
        if (phase_ == 1) CHECK(fps <= 75);
        if (phase_ == 4) CHECK(fps <= 21);
        ++phase_;
        frames_ = 0;
        phaseStart_ = Clock::now();
        if (phase_ == 5) { glfwSetWindowShouldClose(window, GLFW_TRUE); return; }
        Chord(window);
        Command(window, commands_[phase_]);
        Key(window, GLFW_KEY_ESCAPE, GLFW_PRESS);
    }
    void Stop() override { stopped_ = true; }
    bool stopped_ = false;
    int phase_ = 0;
    int updates_ = 0;
private:
    static constexpr std::array<const char*, 5> commands_ = {"", "-fps-cap true 60", "-fps-cap false",
        "-vsync true", "-fps-cap true 15"};
    static constexpr std::array<const char*, 5> names_ = {"vsync-off cap-30", "vsync-off cap-60",
        "vsync-off uncapped", "vsync-on uncapped", "vsync-on cap-15"};
    Clock::time_point start_, phaseStart_;
    bool injected_ = false;
    int frames_ = 0;
};
}

TEST(NativePlayerRoutesDebugInputAndAppliesCommandsDuringTheRun) {
    // A real native window and swap exercise VSync and live cap changes. Input is injected through
    // the installed GLFW callbacks; no desktop automation or test-only product hooks are used.
    DebugPlayer player;
    pixie::RunConfig config;
    config.title = "Pixie player debug verification";
    config.width = 640;
    config.height = 240;
    config.vsync = false;
    config.frameRateCap = 30;
    config.quitAfterSeconds = 8;
    CHECK(pixie::Run(player, config) == 0);
    CHECK(player.stopped_ && player.phase_ == 5 && player.updates_ > 30);
}

namespace {
class MetricsPlayer final : public pixie::App {
public:
    MetricsPlayer() : counter(metrics.RegisterCounter("native.updates")) {}
    pixie::Telemetry* GetTelemetry() override { ++queries; return &metrics; }
    void Update(const pixie::FrameTime&,const pixie::Input&) override { metrics.Increment(counter); }
    void Render(const pixie::FrameTime&,const pixie::Input&) override {
        glClearColor(0.03f,0.06f,0.09f,1);glClear(GL_COLOR_BUFFER_BIT);
        auto* window=glfwGetCurrentContext();
        if(phase==0) {
            CHECK(!metrics.Enabled());
            Chord(window);Command(window,"-telemetry true");Key(window,GLFW_KEY_ESCAPE,GLFW_PRESS);
            Key(window,GLFW_KEY_F3,GLFW_PRESS);Key(window,GLFW_KEY_F3,GLFW_RELEASE);
            phase=1;return;
        }
        if(++frames<6) return;
        frames=0;
        if(phase==1) {
#ifdef PIXIE_DEVELOPMENT
            CHECK(metrics.Enabled() && metrics.Snapshot()[0].counter>0);
#else
            CHECK(!metrics.Enabled() && metrics.Snapshot()[0].counter==0);
#endif
            held=metrics.Snapshot()[0].counter;
            Chord(window);Command(window,"-telemetry false");Key(window,GLFW_KEY_ESCAPE,GLFW_PRESS);
            phase=2;
        } else if(phase==2) {
            CHECK(!metrics.Enabled() && metrics.Snapshot()[0].counter==held);
            Chord(window);Command(window,"-telemetry true");Key(window,GLFW_KEY_ESCAPE,GLFW_PRESS);
            phase=3;
        } else {
#ifdef PIXIE_DEVELOPMENT
            CHECK(metrics.Enabled() && metrics.Snapshot()[0].counter>held);
#else
            CHECK(!metrics.Enabled() && metrics.Snapshot()[0].counter==0);
#endif
            phase=4;glfwSetWindowShouldClose(window,GLFW_TRUE);
        }
    }
    pixie::Telemetry metrics;
    pixie::MetricHandle counter;
    std::uint64_t held=0;
    int frames=0,phase=0,queries=0;
};
}

TEST(NativePlayerTelemetryOnlyAccessesAppCollectionInDevelopment) {
    MetricsPlayer app;
    pixie::RunConfig config;config.title="Native telemetry verification";config.width=900;config.height=540;
    config.vsync=false;config.frameRateCap=60;config.quitAfterSeconds=3;
    CHECK(pixie::Run(app,config)==0);
    CHECK(app.phase==4);
#ifdef PIXIE_DEVELOPMENT
    CHECK(app.queries > 0);
#else
    CHECK(app.queries == 0);
#endif
}

#ifdef PIXIE_DEVELOPMENT
TEST(NativeLocalDebugPausesUpdatesAndInputWhileRenderingAndScalesFixedSteps) {
    class Player final : public pixie::App, public pixie::PlayerDebug {
    public:
        bool Start(pixie::Window& window) override {
            // Simulate a 3D game that captured its pointer before the pause.
            if (glfwGetWindowAttrib(window.Handle(), GLFW_VISIBLE) ||
                glfwGetWindowAttrib(window.Handle(), GLFW_FOCUSED)) return false;
            window.SetCursorCaptured(true);
            return true;
        }
        bool Execute(std::string_view line, std::string& output) override {
            if (line == "pause") paused = true;
            else if (line == "resume") paused = false;
            else return false;
            output = paused ? "Paused" : "Running";
            ++commands;
            return true;
        }
        std::string Help() const override { return "pause\nresume"; }
        bool Paused() const override { return paused; }
        double TimeScale() const override { return 4; }

        void Update(const pixie::FrameTime& time, const pixie::Input& input) override {
            CHECK(!paused);
            CHECK(time.delta == 1.0 / 60.0);
            CHECK(!input.IsDown(pixie::Key::A) && !input.WasPressed(pixie::Key::A));
            if (commands == 2) {
                CHECK(input.WasReleased(pixie::Key::B) == (updates == 0));
                CHECK(input.WasReleased(pixie::MouseButton::Left) == (updates == 0));
                CHECK(!input.IsDown(pixie::MouseButton::Right) && input.Scroll() == pxVec2(0.0));
                CHECK(input.Events().size() < 110);
                for (const auto& event : input.Events()) {
                    if (const auto* key = std::get_if<pixie::KeyEvent>(&event)) {
                        CHECK(key->key == pixie::Key::B && key->Released());
                        ++keyReleases;
                    } else if (const auto* mouse = std::get_if<pixie::MouseButtonEvent>(&event)) {
                        CHECK(mouse->button == pixie::MouseButton::Left && mouse->Released());
                        ++mouseReleases;
                    } else if (const auto* resize = std::get_if<pixie::FramebufferResizeEvent>(&event)) {
                        if (resize->size.width == 1511 && resize->size.height == 500) ++lifecycle;
                    } else if (const auto* device = std::get_if<pixie::JoystickConnectionEvent>(&event)) {
                        if (lifecycle == 1 && device->joystick == GLFW_JOYSTICK_LAST && device->connected) ++lifecycle;
                    } else if (const auto* focus = std::get_if<pixie::InputFocusEvent>(&event)) {
                        if ((lifecycle == 2 && !focus->focused) || (lifecycle == 3 && focus->focused)) ++lifecycle;
                    }
                    CHECK(!std::holds_alternative<pixie::TextInputEvent>(event));
                    CHECK(!std::holds_alternative<pixie::MouseScrollEvent>(event));
                }
            }
            ++updates;
        }
        void Render(const pixie::FrameTime& time, const pixie::Input& input) override {
            auto* window = glfwGetCurrentContext();
            if (time.index == 0) {
                CHECK(glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_DISABLED);
                updates = 0;
                frozen = time.elapsed;
                const auto mouse = glfwSetMouseButtonCallback(window, nullptr);
                glfwSetMouseButtonCallback(window, mouse);
                CHECK(mouse != nullptr);
                if (mouse) mouse(window, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, 0);
                Key(window, GLFW_KEY_B, GLFW_PRESS);
                Chord(window);
                Command(window, "pause");
                Key(window, GLFW_KEY_ESCAPE, GLFW_PRESS);
                Key(window, GLFW_KEY_A, GLFW_PRESS);
                if (mouse) mouse(window, GLFW_MOUSE_BUTTON_RIGHT, GLFW_PRESS, 0);
            } else if (time.index <= 4) {
                CHECK(glfwGetInputMode(window, GLFW_CURSOR) == GLFW_CURSOR_NORMAL);
                CHECK(updates == 0 && time.elapsed == frozen);
                CHECK(time.alpha == 1 && time.delta == 0);
                CHECK(!input.IsDown(pixie::Key::A) && !input.WasPressed(pixie::Key::A));
                if (time.index == 1) {
                    const auto resize = glfwSetFramebufferSizeCallback(window, nullptr);
                    glfwSetFramebufferSizeCallback(window, resize);
                    const auto joystick = glfwSetJoystickCallback(nullptr);
                    glfwSetJoystickCallback(joystick);
                    const auto focus = glfwSetWindowFocusCallback(window, nullptr);
                    glfwSetWindowFocusCallback(window, focus);
                    CHECK(resize && joystick && focus);
                    if (resize) for (int i = 0; i < 512; ++i) resize(window, 1000 + i, 500);
                    if (joystick) joystick(GLFW_JOYSTICK_LAST, GLFW_CONNECTED);
                    if (focus) {
                        focus(window, GLFW_FALSE);
                        focus(window, GLFW_TRUE);
                    }
                }
                if (time.index == 2) {
                    Character(window, 'x');
                    Key(window, GLFW_KEY_A, GLFW_PRESS);
                    const auto scroll = glfwSetScrollCallback(window, nullptr);
                    glfwSetScrollCallback(window, scroll);
                    if (scroll) scroll(window, 0, 5);
                }
                if (time.index == 3) {
                    Chord(window);
                    Command(window, "resume");
                    Key(window, GLFW_KEY_ESCAPE, GLFW_PRESS);
                }
            } else if (time.index == 8) {
                glfwSetWindowShouldClose(window, GLFW_TRUE);
            }
        }
        bool paused = false;
        double frozen = 0;
        int commands = 0;
        int updates = 0;
        int lifecycle = 0;
        int keyReleases = 0;
        int mouseReleases = 0;
    } player;
    pixie::RunConfig config;
    config.hidden = true;
    config.vsync = false;
    config.frameRateCap = 30;
    config.quitAfterSeconds = 3;
    CHECK(pixie::RunWithDebug(player, config, player) == 0);
    CHECK(player.commands == 2 && !player.paused);
    CHECK(player.lifecycle == 4 && player.keyReleases == 1 && player.mouseReleases == 1);
    // Four frames at 30 Hz and 4x speed normally advance 32 fixed steps.
    CHECK(player.updates >= 12);
}

TEST(NativeLocalDebugDoesNotControlCaptureOrExternalFrameDrivers) {
    class Player final : public pixie::App, public pixie::PlayerDebug {
    public:
        bool Execute(std::string_view, std::string&) override { CHECK(false); return false; }
        std::string Help() const override { CHECK(false); return {}; }
        bool Paused() const override { CHECK(false); return false; }
        double TimeScale() const override { CHECK(false); return 1; }
        void Update(const pixie::FrameTime&, const pixie::Input&) override { ++updates; }
        void Render(const pixie::FrameTime& time, const pixie::Input&) override {
            CHECK(time.alpha == expectedAlpha);
            ++frames;
            if (frames >= 3) glfwSetWindowShouldClose(glfwGetCurrentContext(), GLFW_TRUE);
        }
        double expectedAlpha = 1;
        int updates = 0;
        int frames = 0;
    } player;
    pixie::RunConfig config;
    config.hidden = true;
    config.vsync = false;
    config.quitAfterSteps = 2;
    CHECK(pixie::RunWithDebug(player, config, player) == 0);
    CHECK(player.updates == 2 && player.frames == 2);
    player.frames = 0;
    player.updates = 0;
    player.expectedAlpha = 0.25;
    int advances = 0;
    config.quitAfterSteps.reset();
    config.quitAfterSeconds = 3;
    config.advanceFrame = [&](double delta) { CHECK(delta >= 0); ++advances; };
    config.renderAlpha = [&] { return player.expectedAlpha; };
    CHECK(pixie::RunWithDebug(player, config, player) == 0);
    CHECK(player.updates == 0 && player.frames == 3 && advances == 3);
}
#endif

TEST(NativePlayerForwardsGlfwLifecycleAndTextEventsInOrder) {
    class EventPlayer final : public pixie::App {
    public:
        bool Start(pixie::Window& window) override {
            window_ = &window;
            return true;
        }

        void Update(const pixie::FrameTime&, const pixie::Input& input) override {
            if (checked_) return;
            checked_ = true;

            // Inject the sequence after the native event poll so startup focus events
            // cannot cancel the text that follows the synthetic focus gain.
            const auto handle = window_->Handle();
            const auto focusCallback = glfwSetWindowFocusCallback(handle, nullptr);
            glfwSetWindowFocusCallback(handle, focusCallback);
            const auto resizeCallback = glfwSetFramebufferSizeCallback(handle, nullptr);
            glfwSetFramebufferSizeCallback(handle, resizeCallback);
            const auto joystickCallback = glfwSetJoystickCallback(nullptr);
            glfwSetJoystickCallback(joystickCallback);
            CHECK(focusCallback && resizeCallback && joystickCallback);
            // A focus loss cancels pending game input but keeps resize and connection events.
            Character(handle, 'x');
            if (resizeCallback) resizeCallback(handle, 701, 503);
            if (joystickCallback) joystickCallback(GLFW_JOYSTICK_LAST, GLFW_CONNECTED);
            if (focusCallback) focusCallback(handle, GLFW_FALSE);
            if (focusCallback) focusCallback(handle, GLFW_TRUE);
            Character(handle, 0x03A9);

            int phase = 0;
            for (const auto& event : input.Events()) {
                if (const auto* text = std::get_if<pixie::TextInputEvent>(&event)) {
                    CHECK(text->codepoint != U'x');
                    if (phase == 4 && text->codepoint == U'\u03A9') ++phase;
                }
                if (const auto* resize = std::get_if<pixie::FramebufferResizeEvent>(&event);
                    phase == 0 && resize && resize->size.width == 701 && resize->size.height == 503) ++phase;
                if (const auto* joystick = std::get_if<pixie::JoystickConnectionEvent>(&event);
                    phase == 1 && joystick && joystick->joystick == GLFW_JOYSTICK_LAST && joystick->connected) ++phase;
                if (const auto* focus = std::get_if<pixie::InputFocusEvent>(&event)) {
                    if ((phase == 2 && !focus->focused) || (phase == 3 && focus->focused)) ++phase;
                }
            }
            delivered = phase == 5;
            window_->Close();
        }

        void Render(const pixie::FrameTime&, const pixie::Input&) override {}
        bool delivered = false;

    private:
        pixie::Window* window_ = nullptr;
        bool checked_ = false;
    } app;

    pixie::RunConfig config;
    config.title = "Native trigger event verification";
    config.width = 400;
    config.height = 300;
    config.quitAfterSeconds = 3;
#ifdef PIXIE_DEVELOPMENT
    config.hidden = true;
#endif
    CHECK(pixie::Run(app, config) == 0);
    CHECK(app.delivered);
}

TEST(NativePlayerAppliesPolygonAntialiasingCommandsOnTheRenderHost) {
    class AntialiasingPlayer final : public pixie::App {
    public:
        bool Start(pixie::Window& window) override { window_ = &window; return true; }
        std::optional<bool> DefaultPolygonAntialiasing() const override { return true; }
        void SetPolygonAntialiasingOverride(std::optional<bool> mode) override { modes.push_back(mode); }
        void Update(const pixie::FrameTime&, const pixie::Input&) override {}
        void Render(const pixie::FrameTime&, const pixie::Input&) override {
            auto* native = window_->Handle();
            if (phase == 0) {
                Chord(native);
                Command(native, "-aa off");
            } else if (phase == 1) {
                CHECK(modes.size() == 1 && modes.back() == false);
                Command(native, "-aa default");
            } else {
                CHECK(modes.size() == 2 && !modes.back());
                window_->Close();
            }
            ++phase;
        }
        pixie::Window* window_ = nullptr;
        std::vector<std::optional<bool>> modes;
        int phase = 0;
    } player;
    pixie::RunConfig config;
    config.title = "Debug AA command verification";
    config.width = 640;
    config.height = 400;
    config.vsync = false;
    config.frameRateCap = 60;
    config.quitAfterSeconds = 3;
#ifdef PIXIE_DEVELOPMENT
    config.hidden = true;
#endif
    CHECK(pixie::Run(player, config) == 0);
    CHECK(player.phase == 3);
}

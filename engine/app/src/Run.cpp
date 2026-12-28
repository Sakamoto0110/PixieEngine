#include "pixie/app/Run.hpp"

#include "DebugConsole.hpp"
#include "DebugOverlay.hpp"
#include "pixie/core/FixedStepper.hpp"
#include "pixie/render/RenderTarget.hpp"
#include "pixie/render/gl/GlLoader.hpp"
#include "pixie/core/Log.hpp"
#include "pixie/core/RateMeter.hpp"
#include "pixie/render/Screenshot.hpp"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <format>
#include <optional>
#include <utility>
#include <vector>

namespace pixie {

namespace {

using Clock = std::chrono::steady_clock;

double Seconds(Clock::duration duration) {
    return std::chrono::duration<double>(duration).count();
}

#ifdef PIXIE_DEVELOPMENT
// Keep the game's outstanding cancellation edges separate from controls used while paused.
// Preserve ordinary lifecycle batches in order. After a long pause, retain the latest resize
// and the latest transitions in each direction for focus and each GLFW joystick.
struct PausedInput {
    Input pending;
    std::vector<InputEvent> lifecycle;

    static int Source(const InputEvent& event) {
        if (std::holds_alternative<FramebufferResizeEvent>(event)) return 0;
        if (const auto* focus = std::get_if<InputFocusEvent>(&event)) return focus->focused ? 1 : 2;
        if (const auto* device = std::get_if<JoystickConnectionEvent>(&event);
            device && device->joystick >= 0 && device->joystick <= GLFW_JOYSTICK_LAST)
            return 3 + device->joystick * 2 + (device->connected ? 1 : 0);
        return -1;
    }

    void Collect(Input& game) {
        for (const auto& event : game.Events()) {
            const int source = Source(event);
            if (source < 0) continue;
            if (lifecycle.size() >= 64) {
                std::erase_if(lifecycle, [source](const InputEvent& old) { return Source(old) == source; });
            }
            lifecycle.push_back(event);
        }
        pending.SyncCursor(game.Cursor());
        game.ResetControls();
    }

    void Resume(Input& game) {
        for (const auto& event : lifecycle) {
            if (const auto* resize = std::get_if<FramebufferResizeEvent>(&event))
                pending.AddFramebufferResize(resize->size);
            else if (const auto* focus = std::get_if<InputFocusEvent>(&event))
                pending.SetFocus(focus->focused);
            else if (const auto* device = std::get_if<JoystickConnectionEvent>(&event))
                pending.AddJoystickConnection(device->joystick, device->connected);
        }
        game = std::move(pending);
    }
};
#endif

struct PlayerInput {
    explicit PlayerInput(const RunConfig& config) : debug(config.vsync, config.frameRateCap, config.telemetry) {}
    Input game;
    DebugConsole debug;
#ifdef PIXIE_DEVELOPMENT
    std::optional<PausedInput> pause;
    void BeginPause() {
        if (pause) return;
        game.ReleaseAll();
        pause.emplace().pending = std::move(game);
        game = Input{};
        game.SyncCursor(pause->pending.Cursor());
    }
#endif
};

// GLFW sends joystick connections to one process-wide callback. Run owns the GLFW session.
class JoystickInput {
public:
    explicit JoystickInput(Input& input) {
        active_ = &input;
        glfwSetJoystickCallback([](int joystick, int event) {
            active_->AddJoystickConnection(joystick, event == GLFW_CONNECTED);
        });
    }

    ~JoystickInput() {
        glfwSetJoystickCallback(nullptr);
        active_ = nullptr;
    }

    JoystickInput(const JoystickInput&) = delete;
    JoystickInput& operator=(const JoystickInput&) = delete;

private:
    static inline Input* active_ = nullptr;
};

PlayerInput& InputOf(GLFWwindow* handle) {
    return *static_cast<PlayerInput*>(glfwGetWindowUserPointer(handle));
}

// GLFW reports the cursor in window coordinates; the engine works in framebuffer pixels, which
// differ when the system scales the display.
pxPoint CursorInPixels(GLFWwindow* handle, double x, double y) {
    int windowWidth = 0;
    int windowHeight = 0;
    int pixelWidth = 0;
    int pixelHeight = 0;
    glfwGetWindowSize(handle, &windowWidth, &windowHeight);
    glfwGetFramebufferSize(handle, &pixelWidth, &pixelHeight);
    const double sx = windowWidth > 0 ? static_cast<double>(pixelWidth) / windowWidth : 1.0;
    const double sy = windowHeight > 0 ? static_cast<double>(pixelHeight) / windowHeight : 1.0;
    return pxPoint(x * sx, y * sy);
}

void ConnectInput(GLFWwindow* handle, PlayerInput& input) {
    glfwSetInputMode(handle, GLFW_LOCK_KEY_MODS, GLFW_TRUE);
    glfwSetWindowUserPointer(handle, &input);
    glfwSetKeyCallback(handle, [](GLFWwindow* window, int key, int scanCode, int action, int mods) {
        auto& state = InputOf(window);
        const bool wasOpen = state.debug.IsOpen();
        const auto code = static_cast<Key>(key);
        if (!state.debug.KeyEvent(code, action != GLFW_RELEASE, action == GLFW_REPEAT)) {
            // A repeat from a key first pressed in the console must not become a new game press.
            if (action != GLFW_REPEAT || state.game.IsDown(code)) {
                state.game.SetKey(key, static_cast<InputAction>(action), static_cast<InputModifiers>(mods), scanCode);
            }
        }
#ifdef PIXIE_DEVELOPMENT
        // Other events in this same poll already belong to the pause.
        if (wasOpen && action == GLFW_PRESS && (code == Key::Enter || code == Key::KeypadEnter)) {
            if (const auto* debug = state.debug.GetPlayerDebug(); debug && debug->Paused()) state.BeginPause();
        }
#endif
        if (wasOpen != state.debug.IsOpen()) {
            double x = 0.0, y = 0.0;
            glfwGetCursorPos(window, &x, &y);
            state.game.SetCursor(CursorInPixels(window, x, y));
            state.game.ReleaseAll();
        }
        if (wasOpen && key == GLFW_KEY_V && action == GLFW_PRESS && (mods & GLFW_MOD_CONTROL) != 0) {
            if (const char* text = glfwGetClipboardString(window)) state.debug.Paste(text);
        }
    });
    glfwSetCharCallback(handle, [](GLFWwindow* window, unsigned int codepoint) {
        auto& state = InputOf(window);
        if (state.debug.IsOpen()) state.debug.Character(codepoint);
        else state.game.AddTextInput(static_cast<char32_t>(codepoint));
    });
    glfwSetMouseButtonCallback(handle, [](GLFWwindow* window, int button, int action, int mods) {
        auto& state = InputOf(window);
        if (!state.debug.IsOpen()) state.game.SetMouseButton(button, static_cast<InputAction>(action), static_cast<InputModifiers>(mods));
    });
    glfwSetCursorPosCallback(handle, [](GLFWwindow* window, double x, double y) {
        auto& state = InputOf(window);
        if (!state.debug.IsOpen()) state.game.SetCursor(CursorInPixels(window, x, y));
    });
    glfwSetScrollCallback(handle, [](GLFWwindow* window, double x, double y) {
        auto& state = InputOf(window);
        if (!state.debug.IsOpen()) state.game.AddScroll(pxVec2(x, y));
    });
    glfwSetWindowFocusCallback(handle, [](GLFWwindow* window, int focused) {
        auto& state = InputOf(window);
        state.game.SetFocus(focused != GLFW_FALSE);
        if (focused == GLFW_FALSE) state.debug.FocusLost();
    });
    glfwSetFramebufferSizeCallback(handle, [](GLFWwindow* window, int width, int height) {
        InputOf(window).game.AddFramebufferResize({width, height});
    });
    double x = 0.0;
    double y = 0.0;
    glfwGetCursorPos(handle, &x, &y);
    input.game.SetCursor(CursorInPixels(handle, x, y));
    input.game.EndUpdate();
}

int RunPlayer(App& app, const RunConfig& config, PlayerInput& input) {
    Window window;
#ifdef PIXIE_DEVELOPMENT
    const bool visible = !config.hidden;
#else
    constexpr bool visible = true;
#endif
    if (!window.Create(config.width, config.height, config.title, visible && !config.windowPosition)) return 1;
    if (config.windowPosition) {
        const auto [x, y] = *config.windowPosition;
        glfwSetWindowPos(window.Handle(), x, y);
        if (visible) glfwShowWindow(window.Handle());
    }
    const Surface& surface = window;
    surface.MakeCurrent();
    GLFWwindow* handle = window.Handle();
#ifdef PIXIE_DEVELOPMENT
    // GLFW uses screen coordinates; capture dimensions are framebuffer pixels.
    for (int attempt = 0; config.exactFramebufferSize && attempt < 3; ++attempt) {
        const auto pixels = surface.GetFramebufferSize();
        if (pixels.width == config.width && pixels.height == config.height) break;
        int width = 0, height = 0;
        glfwGetWindowSize(handle, &width, &height);
        if (pixels.width <= 0 || pixels.height <= 0) break;
        glfwSetWindowSize(handle, std::max(1, width * config.width / pixels.width),
                         std::max(1, height * config.height / pixels.height));
        window.PollEvents();
    }
    if (config.exactFramebufferSize) {
        const auto pixels = surface.GetFramebufferSize();
        if (pixels.width != config.width || pixels.height != config.height) {
            LogError("The requested capture framebuffer size is unavailable");
            return 1;
        }
    }
#endif
    if (!LoadGl()) {
        return 1;
    }
    window.SetVsync(config.vsync);
    LogInfo("PixieEngine " PIXIE_PRODUCT_VERSION);
    LogInfo(std::format("Update rate: {} Hz; frame cap: {}; vsync: {}", config.updateRate,
                        config.frameRateCap > 0.0 ? std::format("{} Hz", config.frameRateCap)
                                                  : std::string("none"),
                        config.vsync ? "on" : "off"));

    std::optional<JoystickInput> joystick;
#ifdef PIXIE_DEVELOPMENT
    if (config.quitAfterSteps || config.advanceFrame) {
        input.game.SetCursor(pxPoint(-1.0, -1.0));
        input.game.EndUpdate();
    } else
#endif
    {
        ConnectInput(handle, input);
        joystick.emplace(input.game);
    }

    if (!app.Start(window)) {
        LogError("App::Start failed");
#ifdef PIXIE_DEVELOPMENT
        if (config.beforeStop) config.beforeStop();
#endif
        app.Stop();
        return 1;
    }

    DebugOverlay overlay;
    if (!overlay.Create()) {
#ifdef PIXIE_DEVELOPMENT
        if (config.beforeStop) config.beforeStop();
#endif
        app.Stop();
        return 1;
    }

    FixedStepper stepper(config.updateRate);
    std::uint64_t frameIndex = 0;

    const auto start = Clock::now();
    auto previous = start;
    window.SetFrameRateCap(config.frameRateCap);
    RateMeter meter(start);
    bool vsync = config.vsync;
    double frameCap = config.frameRateCap;
    std::optional<bool> polygonAntialiasing;
    Telemetry telemetry;
    const auto updateMetric = telemetry.RegisterTiming("host.update");
    const auto renderMetric = telemetry.RegisterTiming("host.render");
    const auto observerMetric = telemetry.RegisterTiming("host.observer");
    std::vector<MetricSnapshot> hostMetrics, appMetrics;
    auto nextMetrics = start;
#ifdef PIXIE_DEVELOPMENT
    const auto* debug = input.debug.GetPlayerDebug();
    bool holdCurrentFrame = false;
#endif

    while (!window.ShouldClose()) {
        input.debug.SetProjectAntialiasing(app.DefaultPolygonAntialiasing());
        window.PollEvents();
        const auto& settings = input.debug.CurrentSettings();
        if (settings.polygonAntialiasing != polygonAntialiasing) {
            polygonAntialiasing = settings.polygonAntialiasing;
            app.SetPolygonAntialiasingOverride(polygonAntialiasing);
        }
        telemetry.SetEnabled(settings.telemetry.value_or(false));
#ifdef PIXIE_DEVELOPMENT
        if (auto* metrics = app.GetTelemetry(); metrics && settings.telemetry) metrics->SetEnabled(*settings.telemetry);
#endif
        if (settings.vsync != vsync) {
            vsync = settings.vsync;
            window.SetVsync(vsync);
            LogInfo(std::format("VSync: {}", vsync ? "on" : "off"));
        }
        if (settings.frameRateCap != frameCap) {
            frameCap = settings.frameRateCap;
            window.SetFrameRateCap(frameCap);
            LogInfo(frameCap > 0 ? std::format("Frame cap: {} Hz", frameCap) : "Frame cap: none");
        }

        const auto now = Clock::now();
        double frameDelta = Seconds(now - previous);
        previous = now;

#ifdef PIXIE_DEVELOPMENT
        if (debug) {
            const bool paused = debug->Paused();
            if (paused) input.BeginPause();
            if (input.pause) {
                // Discard time and controls accumulated during the pause, including the
                // final poll that resumes play. Draw the current state until the next step.
                frameDelta = 0;
                stepper.Drop();
                // App::Update normally applies pointer capture, but no step runs here.
                window.SetCursorCaptured(false);
                input.pause->Collect(input.game);
                if (!paused) {
                    input.pause->Resume(input.game);
                    input.pause.reset();
                }
                holdCurrentFrame = true;
            } else {
                frameDelta *= debug->TimeScale();
            }
        }
#endif
        double advanceDelta = frameDelta;
#ifdef PIXIE_DEVELOPMENT
        if (config.quitAfterSteps) {
            advanceDelta = stepper.Steps() < *config.quitAfterSteps ? stepper.StepSeconds() : 0.0;
        }
        if (config.advanceFrame) {
            const TelemetryScope measure(telemetry, updateMetric);
            config.advanceFrame(frameDelta);
        } else
#endif
        // Each fixed update consumes the current transients. A frame with no step keeps them.
        stepper.Advance(advanceDelta, [&](const FrameTime& time) {
#ifdef PIXIE_DEVELOPMENT
            holdCurrentFrame = false;
#endif
            {
                const TelemetryScope measure(telemetry,updateMetric);
                app.Update(time, input.game);
            }
            if (app.ConsumeInputReset()) {
                // Preserve hardware keys already routed to the game as held levels.
                // The destination still receives a clean event batch and no pointer capture.
                std::vector<int> held;
                for (int key = GLFW_KEY_SPACE; key <= GLFW_KEY_LAST; ++key) {
                    if (input.game.IsDown(static_cast<Key>(key)) && glfwGetKey(window.Handle(), key) == GLFW_PRESS)
                        held.push_back(key);
                }
                input.game.ResetControls();
                for (const int key : held) input.game.SetKey(key, true);
            }
            input.game.EndUpdate();
            meter.CountUpdate();
        });
#ifdef PIXIE_DEVELOPMENT
        if (config.beforeRender) config.beforeRender();
#endif

        bool quitting =
            config.quitAfterSeconds > 0.0 && Seconds(now - start) >= config.quitAfterSeconds;
#ifdef PIXIE_DEVELOPMENT
        if (config.quitAfterSteps) quitting = stepper.Steps() >= *config.quitAfterSteps;
#endif
        const FramebufferSize size = surface.GetFramebufferSize();
        if (size.width > 0 && size.height > 0) {
            SetViewport(size);
            const double drawnDelta = std::min(frameDelta, FixedStepper::kMaxFrameDelta);
            {
                const TelemetryScope measure(telemetry,renderMetric);
                auto renderTime = stepper.RenderTime(drawnDelta, frameIndex);
#ifdef PIXIE_DEVELOPMENT
                if (config.quitAfterSteps || holdCurrentFrame) renderTime.alpha = 1.0;
                if (config.renderAlpha) renderTime.alpha = config.renderAlpha();
#endif
                app.Render(renderTime, input.game);
#ifdef PIXIE_DEVELOPMENT
                // Host captures can complete before App draws the debug overlay.
                if (config.afterRender) config.afterRender(size);
#endif
            }
            {
                const TelemetryScope observer(telemetry,observerMetric);
#ifdef PIXIE_DEVELOPMENT
                auto* metrics = app.GetTelemetry(); // Reacquire after callbacks: sessions can rebuild their World.
                const bool appEnabled = metrics && metrics->Enabled();
#else
                constexpr bool appEnabled = false;
#endif
                if (input.debug.ShowsRates() && now >= nextMetrics) {
                    hostMetrics = telemetry.Snapshot();
#ifdef PIXIE_DEVELOPMENT
                    appMetrics = metrics ? metrics->Snapshot() : std::vector<MetricSnapshot>{};
#endif
                    nextMetrics = now+std::chrono::milliseconds(500);
                }
                overlay.Draw(input.debug,size,meter.FramesPerSecond(),meter.UpdatesPerSecond(),Seconds(now-start),
                             hostMetrics,appMetrics,telemetry.Enabled(),appEnabled);
            }
            if (quitting && !config.screenshotPath.empty()) {
                SaveFramebufferPng(config.screenshotPath, size);
            }
            window.Present();
            ++frameIndex;
            meter.CountFrame();
        } else {
#ifdef PIXIE_DEVELOPMENT
            // A host must complete/reject a queued capture even without a drawable surface.
            if (config.afterRender) config.afterRender(size);
#endif
            // Minimized: there is nothing to draw, so do not spin.
            window.WaitEvents(0.05);
        }

        window.WaitForFrame();

        if (meter.Sample(Clock::now())) {
            const auto rates = std::format("{:.1f} fps | {:.1f} ups", meter.FramesPerSecond(),
                                           meter.UpdatesPerSecond());
#ifdef PIXIE_DEVELOPMENT
            LogInfo(rates);
#endif
            window.SetTitle(std::format("{} | {}", config.title, rates));
        }
        if (quitting) {
            window.Close();
        }
    }

    overlay.Destroy();
#ifdef PIXIE_DEVELOPMENT
    if (config.quitAfterSteps) LogInfo(std::format("Completed {} fixed steps; capture alpha: 1", stepper.Steps()));
    if (config.beforeStop) config.beforeStop();
#endif
    app.Stop();
    return 0;
}

} // namespace

int Run(App& app, const RunConfig& config) {
    // Callback state outlives the window, including its destruction.
    PlayerInput input(config);
    return RunPlayer(app, config, input);
}

#ifdef PIXIE_DEVELOPMENT
int RunWithDebug(App& app, const RunConfig& config, PlayerDebug& debug) {
    PlayerInput input(config);
    if (!config.quitAfterSteps && !config.advanceFrame) input.debug.SetPlayerDebug(debug);
    return RunPlayer(app, config, input);
}
#endif

} // namespace pixie

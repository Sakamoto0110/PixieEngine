#include "pixie/platform/Window.hpp"

#include "FrameLimiter.hpp"
#include "pixie/core/Log.hpp"
#include "pixie/platform/Input.hpp"
#include <GLFW/glfw3.h>
#include <format>

namespace pixie {

struct Window::State {
    FrameLimiter limiter{0.0};
    std::unique_ptr<Input> input;
};

namespace {

Input& WindowInput(GLFWwindow* window) {
    return *static_cast<Input*>(glfwGetWindowUserPointer(window));
}

pxPoint FramebufferCursor(GLFWwindow* window, double x, double y) {
    int width = 0, height = 0, pixelWidth = 0, pixelHeight = 0;
    glfwGetWindowSize(window, &width, &height);
    glfwGetFramebufferSize(window, &pixelWidth, &pixelHeight);
    return {width > 0 ? x * pixelWidth / width : x, height > 0 ? y * pixelHeight / height : y};
}

void SyncCursor(GLFWwindow* window) {
    double x = 0, y = 0;
    glfwGetCursorPos(window, &x, &y);
    WindowInput(window).SyncCursor(FramebufferCursor(window, x, y));
}

} // namespace

Window::Window() = default;
Window::Window(GLFWwindow* handle) : handle_(handle) {}

Window::~Window() {
    if (ownsSession_) {
        if (handle_) glfwDestroyWindow(handle_);
        glfwTerminate();
    }
}

bool Window::Create(int width, int height, const std::string& title, bool visible) {
    if (handle_ || ownsSession_) return false;
    glfwSetErrorCallback([](int code, const char* description) {
        LogError(std::format("GLFW {}: {}", code, description));
    });
    if (glfwInit() != GLFW_TRUE) {
        LogError("GLFW initialization failed");
        return false;
    }
    ownsSession_ = true;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 4);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 5);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
    glfwWindowHint(GLFW_VISIBLE, visible ? GLFW_TRUE : GLFW_FALSE);
#ifndef NDEBUG
    glfwWindowHint(GLFW_OPENGL_DEBUG_CONTEXT, GLFW_TRUE);
#endif
    handle_ = glfwCreateWindow(width, height, title.c_str(), nullptr, nullptr);
    if (!handle_) LogError("Could not create a window with an OpenGL 4.5 core context");
    return handle_ != nullptr;
}

void Window::MakeCurrent() const { glfwMakeContextCurrent(handle_); }
void Window::Present() const { glfwSwapBuffers(handle_); }
void Window::SetVsync(bool enabled) const { glfwSwapInterval(enabled ? 1 : 0); }
void Window::SetCursorCaptured(bool captured) const {
    const int mode = captured ? GLFW_CURSOR_DISABLED : GLFW_CURSOR_NORMAL;
    if (glfwGetInputMode(handle_, GLFW_CURSOR) != mode) glfwSetInputMode(handle_, GLFW_CURSOR, mode);
}
bool Window::ShouldClose() const { return glfwWindowShouldClose(handle_) != GLFW_FALSE; }
void Window::Close() const { glfwSetWindowShouldClose(handle_, GLFW_TRUE); }
void Window::PollEvents() const { glfwPollEvents(); }
void Window::WaitEvents(double seconds) const { glfwWaitEventsTimeout(seconds); }

Input* Window::EnableInput() {
    if (!ownsSession_ || !handle_) return nullptr;
    if (state_ && state_->input) return state_->input.get();
    if (glfwGetWindowUserPointer(handle_)) return nullptr;

    if (!state_) state_ = std::make_unique<State>();
    state_->input = std::make_unique<Input>();
    glfwSetWindowUserPointer(handle_, state_->input.get());
    glfwSetInputMode(handle_, GLFW_LOCK_KEY_MODS, GLFW_TRUE);
    SyncCursor(handle_);
    state_->input->EndUpdate();

    glfwSetKeyCallback(handle_, [](GLFWwindow* window, int key, int scanCode, int action, int modifiers) {
        WindowInput(window).SetKey(key, static_cast<InputAction>(action), static_cast<InputModifiers>(modifiers), scanCode);
    });
    glfwSetCharCallback(handle_, [](GLFWwindow* window, unsigned int codepoint) {
        WindowInput(window).AddTextInput(static_cast<char32_t>(codepoint));
    });
    glfwSetCursorPosCallback(handle_, [](GLFWwindow* window, double x, double y) {
        WindowInput(window).SetCursor(FramebufferCursor(window, x, y));
    });
    glfwSetMouseButtonCallback(handle_, [](GLFWwindow* window, int button, int action, int modifiers) {
        WindowInput(window).SetMouseButton(button, static_cast<InputAction>(action), static_cast<InputModifiers>(modifiers));
    });
    glfwSetScrollCallback(handle_, [](GLFWwindow* window, double x, double y) {
        WindowInput(window).AddScroll({x, y});
    });
    glfwSetWindowFocusCallback(handle_, [](GLFWwindow* window, int focused) {
        SyncCursor(window);
        WindowInput(window).SetFocus(focused != GLFW_FALSE);
    });
    glfwSetFramebufferSizeCallback(handle_, [](GLFWwindow* window, int width, int height) {
        SyncCursor(window);
        WindowInput(window).AddFramebufferResize({width, height});
    });
    return state_->input.get();
}

void Window::SetFrameRateCap(double rate) {
    if (!state_) state_ = std::make_unique<State>();
    state_->limiter.SetRate(rate);
}
void Window::WaitForFrame() { if (state_) state_->limiter.Wait(); }


FramebufferSize Window::GetFramebufferSize() const {
    FramebufferSize size;
    glfwGetFramebufferSize(handle_, &size.width, &size.height);
    return size;
}

void Window::SetTitle(const std::string& title) {
    glfwSetWindowTitle(handle_, title.c_str());
}

} // namespace pixie

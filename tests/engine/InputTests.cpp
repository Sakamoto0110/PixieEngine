#include "Check.hpp"

#include "pixie/app/ScrollList.hpp"
#include "pixie/platform/Input.hpp"
#include "pixie/platform/Window.hpp"

#include <GLFW/glfw3.h>
#include <array>
#include <cmath>

using pixie::Input;
using pixie::Key;
using pixie::MouseButton;

TEST(StandaloneWindowRoutesOrderedInputAndCancelsHeldControls) {
    using namespace pixie;
    Window window;
    CHECK(window.EnableInput() == nullptr);
    if (!window.Create(72, 48, "Standalone input test", false)) {
        CHECK(false);
        return;
    }
    auto* native = window.Handle();
    Window borrowed(native);
    CHECK(borrowed.EnableInput() == nullptr);
    Input* input = window.EnableInput();
    CHECK(input && window.EnableInput() == input);
    if (!input) return;

    // Invoke the installed GLFW callbacks directly to keep event order independent of the desktop.
    const auto key = glfwSetKeyCallback(native, nullptr);
    const auto cursor = glfwSetCursorPosCallback(native, nullptr);
    const auto button = glfwSetMouseButtonCallback(native, nullptr);
    const auto scroll = glfwSetScrollCallback(native, nullptr);
    const auto focus = glfwSetWindowFocusCallback(native, nullptr);
    glfwSetKeyCallback(native, key);
    glfwSetCursorPosCallback(native, cursor);
    glfwSetMouseButtonCallback(native, button);
    glfwSetScrollCallback(native, scroll);
    glfwSetWindowFocusCallback(native, focus);
    CHECK(key && cursor && button && scroll && focus);
    if (!key || !cursor || !button || !scroll || !focus) return;

    const auto size = window.GetFramebufferSize();
    int width = 0, height = 0;
    glfwGetWindowSize(native, &width, &height);
    CHECK(width > 0 && height > 0);
    if (width <= 0 || height <= 0) return;
    double x = 0, y = 0;
    glfwGetCursorPos(native, &x, &y);
    key(native, GLFW_KEY_A, 30, GLFW_PRESS, GLFW_MOD_SHIFT);
    cursor(native, x + 5, y + 7);
    button(native, GLFW_MOUSE_BUTTON_LEFT, GLFW_PRESS, GLFW_MOD_SHIFT);
    scroll(native, 0, 1);
    const auto events = input->Events();
    CHECK(events.size() == 4);
    if (events.size() == 4) {
        CHECK(std::holds_alternative<KeyEvent>(events[0]));
        const auto* move = std::get_if<MouseMoveEvent>(&events[1]);
        CHECK(move && std::abs(move->position.x - (x + 5) * size.width / width) < 0.001 &&
                      std::abs(move->position.y - (y + 7) * size.height / height) < 0.001);
        const auto* click = std::get_if<MouseButtonEvent>(&events[2]);
        const auto* wheel = std::get_if<MouseScrollEvent>(&events[3]);
        CHECK(move && click && click->position == move->position);
        CHECK(move && wheel && wheel->position == move->position);
    }
    input->EndUpdate();
    focus(native, GLFW_FALSE);
    CHECK(input->WasReleased(Key::A) && input->WasReleased(MouseButton::Left));
    CHECK(!input->Events().empty() && std::holds_alternative<InputFocusEvent>(input->Events().back()));
}

TEST(ScrollListAppliesOrderedPointerEventsAndClampsToItsContent) {
    using namespace pixie;
    ScrollList list;
    list.SetLayout({10, 20}, {60, 30}, 10, 8);
    const std::array<InputEvent, 3> events{
        MouseScrollEvent{{0, -2.5}, {20, 24}, InputModifiers::None},
        MouseButtonEvent{MouseButton::Left, InputAction::Press, InputModifiers::None, {20, 28}},
        MouseScrollEvent{{0, -20}, {80, 24}, InputModifiers::None}};
    list.Update(events);
    CHECK(list.SelectedRow() == 3);
    CHECK(list.Offset() == 25);
    CHECK((list.VisibleRows() == std::pair<std::size_t, std::size_t>{2, 6}));
    CHECK(!list.RowAt({10, 50}));
    list.SetLayout({10, 20}, {60, 30}, 10, 2);
    CHECK(!list.SelectedRow() && list.Offset() == 0 && !list.RowAt({11, 47}));
}

TEST(PressBetweenUpdatesIsSeenByTheNextUpdateOnce) {
    Input input;
    input.SetKey(static_cast<int>(Key::Space), true);
    input.SetKey(static_cast<int>(Key::Space), false);
    // Pressed and released before any update ran: the update still sees both.
    CHECK(input.WasPressed(Key::Space));
    CHECK(input.WasReleased(Key::Space));
    CHECK(!input.IsDown(Key::Space));
    input.EndUpdate();
    CHECK(!input.WasPressed(Key::Space));
    CHECK(!input.WasReleased(Key::Space));
}

TEST(HeldKeyStaysDownAcrossUpdates) {
    Input input;
    input.SetKey(static_cast<int>(Key::A), true);
    input.EndUpdate();
    input.SetKey(static_cast<int>(Key::A), true); // a repeat is not a new press
    CHECK(input.IsDown(Key::A));
    CHECK(!input.WasPressed(Key::A));
}

TEST(MouseButtonsScrollAndMovementAccumulateUntilAnUpdate) {
    Input input;
    input.SetCursor(pxPoint(10.0, 20.0));
    input.EndUpdate();
    input.SetMouseButton(static_cast<int>(MouseButton::Right), true);
    input.SetCursor(pxPoint(15.0, 18.0));
    input.SetCursor(pxPoint(25.0, 30.0));
    input.AddScroll(pxVec2(0.0, 1.0));
    input.AddScroll(pxVec2(0.0, 2.0));
    CHECK(input.WasPressed(MouseButton::Right));
    CHECK(input.CursorMoved() == pxVec2(15.0, 10.0));
    CHECK(input.Scroll() == pxVec2(0.0, 3.0));
    input.EndUpdate();
    CHECK(input.IsDown(MouseButton::Right));
    CHECK(input.CursorMoved() == pxVec2(0.0, 0.0));
    CHECK(input.Scroll() == pxVec2(0.0, 0.0));
}

TEST(UnknownCodesAreIgnored) {
    Input input;
    input.SetKey(-1, true);
    input.SetKey(Input::kKeyCount, true);
    input.SetMouseButton(Input::kButtonCount, true);
    CHECK(!input.IsDown(static_cast<Key>(-1)));
}

TEST(ModalInputCancelsHeldControlsAndDiscardsPendingActions) {
    Input input;
    input.SetKey(static_cast<int>(Key::A), true);
    input.SetMouseButton(static_cast<int>(MouseButton::Left), true);
    input.EndUpdate();
    input.SetKey(static_cast<int>(Key::B), true);
    input.SetKey(static_cast<int>(Key::B), false);
    input.SetCursor(pxPoint(80.0, 30.0));
    input.AddScroll(pxVec2(0.0, 4.0));
    input.ReleaseAll();
    CHECK(!input.IsDown(Key::A) && input.WasReleased(Key::A) && !input.WasPressed(Key::A));
    CHECK(!input.IsDown(MouseButton::Left) && input.WasReleased(MouseButton::Left));
    CHECK(!input.WasPressed(Key::B) && !input.WasReleased(Key::B));
    CHECK(input.Cursor() == pxPoint(80.0, 30.0));
    CHECK(input.CursorMoved() == pxVec2(0.0) && input.Scroll() == pxVec2(0.0));
    input.EndUpdate();
    CHECK(!input.WasReleased(Key::A) && !input.WasReleased(MouseButton::Left));
}

TEST(OrderedInputRetainsIntermediateTransitionsRepeatAndModifiers) {
    using namespace pixie;
    Input input;
    input.SetKey(65, InputAction::Press, InputModifiers::Shift, 30);
    input.SetMouseButton(0, InputAction::Press, InputModifiers::Control);
    input.SetKey(65, InputAction::Release, InputModifiers::Alt, 30);
    input.SetKey(65, InputAction::Press, InputModifiers::None, 30);
    input.SetKey(65, InputAction::Repeat, InputModifiers::Super, 30);
    const auto events = input.Events();
    CHECK(events.size() == 5);
    CHECK(std::get<KeyEvent>(events[0]).Pressed());
    CHECK(std::get<KeyEvent>(events[0]).modifiers == InputModifiers::Shift);
    CHECK(std::get<KeyEvent>(events[0]).scanCode == 30);
    CHECK(std::get<MouseButtonEvent>(events[1]).Pressed());
    CHECK(std::get<KeyEvent>(events[2]).Released());
    CHECK(std::get<KeyEvent>(events[3]).Pressed());
    CHECK(std::get<KeyEvent>(events[4]).Repeat());
    CHECK(input.WasPressed(Key::A) && input.WasReleased(Key::A) && input.IsDown(Key::A));
    input.EndUpdate(); CHECK(input.Events().empty()); CHECK(input.IsDown(Key::A));
    input.SetKey(65, InputAction::Repeat, InputModifiers::None);
    CHECK(!input.WasPressed(Key::A)); CHECK(input.Events().size() == 1);
}

TEST(InputCancellationRetainsOneReleaseUntilTheNextFixedUpdate) {
    using namespace pixie;
    Input input; input.SetKey(65, true); input.SetMouseButton(1, true);
    input.ReleaseAll(); input.ReleaseAll();
    CHECK(!input.IsDown(Key::A) && input.WasReleased(Key::A) && !input.WasPressed(Key::A));
    CHECK(input.Events().size() == 2);
    CHECK(std::get<KeyEvent>(input.Events()[0]).Released());
    CHECK(std::get<MouseButtonEvent>(input.Events()[1]).Released());
    input.EndUpdate(); CHECK(input.Events().empty());
    input.SetKey(65, InputAction::Repeat, InputModifiers::None);
    CHECK(input.Events().empty());
}

TEST(FocusCancellationKeepsAReleaseOfAPreviouslyConsumedHeldKeyOnce) {
    using namespace pixie;
    Input input; input.SetKey(65, true); input.EndUpdate();
    input.SetKey(65, InputAction::Release, InputModifiers::None);
    input.ReleaseAll(); input.ReleaseAll();
    CHECK(input.WasReleased(Key::A)); CHECK(input.Events().size() == 1);
    input.EndUpdate(); input.SetKey(65, InputAction::Release, InputModifiers::None);
    CHECK(input.Events().empty());
}

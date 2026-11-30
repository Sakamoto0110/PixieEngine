#include "Check.hpp"
#include "pixie/runtime/ActionInput.hpp"
#include "pixie/runtime/Hud.hpp"

#include <array>
#include <vector>

using namespace pixie;

namespace {

constexpr pxVec2 viewport{320, 180};
constexpr HudLayout bottomRight{{1, 1}, {1, 1}, {-88, -40}, {-8, -8}};
constexpr int Left = static_cast<int>(MouseButton::Left);

void KeyDown(Input& input, Key key, bool down) { input.SetKey(static_cast<int>(key), down); }

} // namespace

TEST(HudAnchorsKeepFixedMarginsAndSupportStretch) {
    CHECK((bottomRight.Resolve(viewport) == pxRect{232, 140, 80, 32}));
    CHECK((bottomRight.Resolve({500, 400}) == pxRect{412, 360, 80, 32}));
    const HudLayout stretch{{0, 0}, {1, 1}, {12, 8}, {-12, -8}};
    CHECK((stretch.Resolve(viewport) == pxRect{12, 8, 296, 164}));
    CHECK(stretch.Resolve({18, 16}).width == 0);
}

TEST(DisplayHudPassesThroughInputAndActionBindingsCanShareAnAction) {
    enum class Action { Use };
    constexpr std::array bindings{ActionBinding<Action>{Action::Use, Key::E},
                                  ActionBinding<Action>{Action::Use, MouseButton::Left}};
    const ActionInput<Action> actions(bindings);
    Hud hud;
    const auto display = hud.Add({});
    CHECK(!hud.SetFocus(display));
    Input raw;
    KeyDown(raw, Key::E, true);
    CHECK(&hud.RouteInput(raw, viewport) == &raw);
    CHECK(actions.IsDown(raw, Action::Use) && actions.WasPressed(raw, Action::Use));
    raw.EndUpdate();
    KeyDown(raw, Key::E, false);
    CHECK(!actions.IsDown(raw, Action::Use) && actions.WasReleased(raw, Action::Use));
    raw.EndUpdate();
    raw.SetMouseButton(Left, true);
    CHECK(actions.IsDown(raw, Action::Use) && actions.WasPressed(raw, Action::Use));
}

TEST(TopHudLayerOwnsItsPointerGestureAndSubsequentKeyboardFocus) {
    Hud hud;
    int lowerEvents = 0;
    int upperPresses = 0;
    int upperReleases = 0;
    int upperMoves = 0;
    int focusedKeys = 0;
    hud.Add({.input = HudInputMode::Interactive, .onInput = [&](const InputEvent&, const pxRect&) {
        ++lowerEvents;
        return false;
    }});
    const auto upper = hud.Add({.layout = bottomRight, .input = HudInputMode::Interactive,
        .onInput = [&](const InputEvent& event, const pxRect&) {
            if (const auto* button = std::get_if<MouseButtonEvent>(&event)) {
                upperPresses += button->Pressed();
                upperReleases += button->Released();
            }
            upperMoves += std::holds_alternative<MouseMoveEvent>(event);
            focusedKeys += std::holds_alternative<KeyEvent>(event);
            return true;
        }});
    Input raw;
    raw.SetCursor({250, 150});
    raw.SetMouseButton(Left, true);
    raw.SetCursor({20, 30});
    raw.SetMouseButton(Left, false);
    KeyDown(raw, Key::E, true);
    const auto& game = hud.RouteInput(raw, viewport);
    CHECK(lowerEvents == 0 && upperPresses == 1 && upperReleases == 1 && upperMoves == 2);
    CHECK(focusedKeys == 1 && hud.Focused() == upper);
    CHECK(game.Events().empty() && game.CursorMoved() == pxVec2(0));
    CHECK((game.Cursor() == pxPoint{20, 30}));
    CHECK(!game.WasPressed(MouseButton::Left) && !game.WasReleased(MouseButton::Left));
    CHECK(!game.IsDown(Key::E));

    raw.EndUpdate();
    raw.SetMouseButton(Left, true);
    CHECK(hud.RouteInput(raw, viewport).WasPressed(MouseButton::Left));
    CHECK(lowerEvents == 1 && hud.Focused() == HudLayerId::None);
}

TEST(HudModalReleasesGameplayAndWaitsForAFreshPress) {
    Hud hud;
    int modalKeys = 0;
    const auto modal = hud.Add({.layout = bottomRight, .input = HudInputMode::Modal, .visible = false,
        .onInput = [&](const InputEvent& event, const pxRect&) {
            modalKeys += std::holds_alternative<KeyEvent>(event);
            return false;
        }});
    Input raw;
    KeyDown(raw, Key::D, true);
    CHECK(hud.RouteInput(raw, viewport).IsDown(Key::D));
    raw.EndUpdate();
    CHECK(hud.SetVisible(modal, true));
    KeyDown(raw, Key::E, true);
    raw.SetCursor({10, 10}); // Outside the modal bounds.
    raw.SetMouseButton(Left, true);
    raw.AddScroll({0, 1});
    raw.AddFramebufferResize({320, 180});
    const auto& blocked = hud.RouteInput(raw, viewport);
    CHECK(blocked.WasReleased(Key::D) && !blocked.IsDown(Key::D));
    CHECK(!blocked.IsDown(Key::E) && !blocked.IsDown(MouseButton::Left));
    CHECK(blocked.Scroll() == pxVec2(0) && modalKeys == 1);
    CHECK(blocked.Events().size() == 2);
    CHECK(hud.Focused() == modal);
    raw.EndUpdate();
    CHECK(hud.SetVisible(modal, false));
    raw.SetKey(static_cast<int>(Key::D), InputAction::Repeat, InputModifiers::None);
    const auto& stillBlocked = hud.RouteInput(raw, viewport);
    CHECK(stillBlocked.Events().empty() && !stillBlocked.IsDown(Key::D));
    raw.EndUpdate();
    KeyDown(raw, Key::D, false);
    KeyDown(raw, Key::D, true);
    raw.SetMouseButton(Left, false);
    const auto& resumed = hud.RouteInput(raw, viewport);
    CHECK(resumed.IsDown(Key::D) && resumed.WasPressed(Key::D));
    CHECK(!resumed.WasReleased(MouseButton::Left) && !resumed.IsDown(Key::E));
}

TEST(InteractiveHudAttachesWithoutDroppingPreviouslyHeldControls) {
    Input raw;
    raw.SetCursor({40, 20});
    KeyDown(raw, Key::D, true);
    raw.EndUpdate();
    KeyDown(raw, Key::E, true);
    Hud hud;
    hud.Add({.input = HudInputMode::Interactive});
    const auto& game = hud.RouteInput(raw, viewport);
    CHECK(game.IsDown(Key::D) && !game.WasPressed(Key::D));
    CHECK(game.WasPressed(Key::E));
    CHECK((game.Cursor() == pxPoint{40, 20} && game.CursorMoved() == pxVec2(0)));
}

TEST(HudGameplayReleasesControlsResetByTheHost) {
    Hud hud;
    hud.Add({.input = HudInputMode::Interactive});
    Input raw;
    KeyDown(raw, Key::A, true);
    raw.SetMouseButton(Left, true);
    CHECK(hud.RouteInput(raw, viewport).IsDown(Key::A));
    raw.ResetControls();
    KeyDown(raw, Key::D, true);
    const auto& game = hud.RouteInput(raw, viewport);
    CHECK(game.WasReleased(Key::A) && !game.IsDown(Key::A));
    CHECK(game.WasReleased(MouseButton::Left) && !game.IsDown(MouseButton::Left));
    CHECK(game.IsDown(Key::D) && game.WasPressed(Key::D));
}

TEST(HudDoesNotLeakAModifierCapturedByTheModal) {
    Hud hud;
    const auto modal = hud.Add({.input = HudInputMode::Modal});
    Input raw;
    KeyDown(raw, Key::LeftShift, true);
    CHECK(!hud.RouteInput(raw, viewport).IsDown(Key::LeftShift));
    raw.EndUpdate();
    CHECK(hud.SetVisible(modal, false));
    KeyDown(raw, Key::E, true);
    const auto& game = hud.RouteInput(raw, viewport);
    CHECK(game.WasPressed(Key::E) && !HasModifier(game.Modifiers(), InputModifiers::Shift));
    CHECK(game.Events().size() == 1);
    if (game.Events().size() == 1) {
        const auto* key = std::get_if<KeyEvent>(&game.Events().front());
        CHECK(key && !HasModifier(key->modifiers, InputModifiers::Shift));
    }
}

#pragma once

#include "pixie/platform/Input.hpp"
#include "pixie/runtime/Export.hpp"

#include <pixie/pxRect.hpp>

#include <array>
#include <cstddef>
#include <deque>
#include <functional>

namespace pixie {

class ScreenCanvas;
class World;
class ProjectSession;

// The two sides are fractions of the viewport plus pixel offsets. Identical
// anchors give a fixed-size rectangle. Different anchors let it stretch.
struct HudLayout {
    pxVec2 anchorMin{0, 0};
    pxVec2 anchorMax{1, 1};
    pxVec2 offsetMin{0, 0};
    pxVec2 offsetMax{0, 0};

    PIXIE_RUNTIME_API pxRect Resolve(pxVec2 viewport) const;
};

enum class HudLayerId : std::size_t { None = 0 };
enum class HudInputMode { Display, Interactive, Modal };

struct HudLayer {
    HudLayout layout;
    HudInputMode input = HudInputMode::Display;
    bool visible = true;
    std::function<void(ScreenCanvas&, const pxRect&)> draw{};
    std::function<bool(const InputEvent&, const pxRect&)> onInput{};
};

// A World owns its HUD. Layers draw in registration order, bottom to top.
// Register them in Build. Input handlers can change visibility and focus.
class Hud {
public:
    PIXIE_RUNTIME_API HudLayerId Add(HudLayer layer);
    PIXIE_RUNTIME_API bool SetVisible(HudLayerId id, bool visible);
    // None releases explicit focus. Hidden and display layers cannot take focus.
    PIXIE_RUNTIME_API bool SetFocus(HudLayerId id);
    PIXIE_RUNTIME_API HudLayerId Focused() const;

    PIXIE_RUNTIME_API void Draw(ScreenCanvas& screen);

    // Called once per fixed update. The result is valid until the next call.
    PIXIE_RUNTIME_API const Input& RouteInput(const Input& input, pxVec2 viewport);

private:
    friend class ProjectSession;
    void ContinueInput(const Hud& previous);
    HudLayer* Find(HudLayerId id);
    const HudLayer* Find(HudLayerId id) const;
    HudLayerId TopModal() const;
    bool UpdateModal();
    bool OfferPointer(const InputEvent& event, pxPoint position, pxVec2 viewport, HudLayerId modal);
    bool OfferKeyboard(const InputEvent& event, pxVec2 viewport, HudLayerId modal);
    void Forward(const InputEvent& event, bool consumed);

    std::deque<HudLayer> layers_;
    std::array<HudLayerId, Input::kButtonCount> pointerOwners_{};
    HudLayerId focused_ = HudLayerId::None;
    Input gameplay_;
    bool routesInput_ = false;
    bool inputStarted_ = false;
    bool modalActive_ = false;
};

// Creates the World-scoped HUD on first use. Projects without a HUD retain the
// same render and input paths.
PIXIE_RUNTIME_API Hud& GetHud(World& world);

} // namespace pixie

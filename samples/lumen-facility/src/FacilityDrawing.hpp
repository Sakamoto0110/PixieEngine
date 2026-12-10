#pragma once

#include "FacilityRun.hpp"
#include "ui/Hud.hpp"

namespace pixie::facility {

inline constexpr pxColorRgba ink{9, 17, 27, 244};
inline constexpr pxColorRgba pale{225, 241, 245};
inline constexpr pxColorRgba muted{139, 171, 187};
inline constexpr pxColorRgba teal{113, 227, 219};
inline constexpr pxColorRgba green{97, 233, 163};
inline constexpr pxColorRgba amber{247, 183, 87};
inline constexpr pxColorRgba red{235, 100, 106};
inline constexpr std::array<pxColorRgba, 3> keyColors{{{248, 192, 103}, {190, 169, 252}, {127, 230, 187}}};

std::string_view Objective(const Run& run);
std::array<gameui::Button, highestFloor + 1> LiftButtons(pxVec2 size, const Run& run, int currentFloor);
void DrawLift(ScreenCanvas& screen, const Run& run, int currentFloor);
void DrawMap(ScreenCanvas& screen, const Run& run, Room current, int floor);
void DrawMinimap(ScreenCanvas& screen, const Run& run, Room current);
void DrawHud(ScreenCanvas& screen, const Run& run, Room current, std::string_view hint);
void DrawSign(ScreenCanvas& screen, pxPoint world, std::string_view label, pxColorRgba color);

} // namespace pixie::facility

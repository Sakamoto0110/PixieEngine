#include "FacilityDrawing.hpp"
#include "FacilityInput.hpp"

#include <cmath>
#include <string>

namespace pixie::facility {
namespace {

using gameui::CenterText;
constexpr gameui::Style hudStyle{font, ink, pale, muted, teal};

void Card(ScreenCanvas& screen, pxRect rect, pxColorRgba edge) {
    gameui::Frame(screen, rect, edge, ink);
}

void DrawHotbar(ScreenCanvas& screen, const Run& run) {
    const auto size = screen.Size();
    if (size.x < 290 || size.y < 260) return;
    std::array<gameui::Slot, hotbarControls.size()> slots{};
    for (std::size_t i = 0; i < run.items.size(); ++i) {
        auto& slot = slots[i];
        slot.key = KeyLabel(hotbarControls[i]);
        slot.selected = run.selected == i;
        if (const auto item = run.items[i]) {
            slot.title = keyNames[*item];
            slot.marker = keyColors[*item];
        }
    }
    constexpr double width = 170;
    gameui::DrawSlots(screen, {size.x - 18 - width, size.y - 71, width, 38}, slots, hudStyle);
}

pxColorRgba FuelColor(const Run& run) {
    return run.restored || run.LiftOnline() ? teal : run.Unstable() ? amber : red;
}

} // namespace

std::string_view Objective(const Run& run) {
    if (run.restored) return "Facility power restored";
    if (!run.flashlight) return "Take the flashlight from the table";
    if (!run.foundGenerator) return "Find the generator in the basement";
    if (!run.startedGenerator) return "Bring fuel from the depot to the generator";
    if (!run.LiftOnline()) return "Refuel the generator to restore elevator service";
    if (run.Cells() < requiredCells) return "Install pairs of cells in the elevator bank";
    if (!run.keys[2]) return "Find the Control Key on floor 3";
    return "Connect the bank to the control panel on floor 4";
}

void DrawHud(ScreenCanvas& screen, const Run& run, Room current, std::string_view hint) {
    const auto size = screen.Size();
    if (size.x < 290 || size.y < 230) return;
    const double width = std::min(418.0, size.x - 36);
    const double height = hint.empty() ? 111 : 135;
    Card(screen, {18, 18, width, height}, {51, 82, 100});
    screen.Rect({18, 18}, {3, height}, run.restored ? green : teal);
    const auto title = IsStairwell(current) ? std::string(Info(current).name)
        : std::string(floorLabels[Info(current).floor - lowestFloor]) + "  /  " + std::string(Info(current).name);
    screen.Text(title, {32, 26}, {font, 20, pale});
    screen.Text(Objective(run), {32, 52}, {font, 14, muted});
    if (run.restored) {
        screen.Text("Control loop stable", {32, 77}, {font, 14, green});
    } else {
        const auto percentage = static_cast<int>(std::ceil(run.fuel * 100));
        const auto fuelText = "Generator  " + std::to_string(percentage) + "%";
        screen.Text(fuelText, {32, 78}, {font, 13, FuelColor(run)});
        gameui::Bar(screen, {32, 99, 108, 3}, run.fuel, {46, 66, 79}, FuelColor(run));
        if (width > 310) {
            const auto bank = "Lift bank  " + std::to_string(run.Cells()) + " / 6";
            screen.Text(bank, {170, 78}, {font, 13, muted});
            screen.Text(run.LiftOnline() ? "Online" : "Standby", {296, 78}, {font, 13, FuelColor(run)});
        }
    }
    if (!hint.empty()) screen.Text(hint, {32, 115}, {font, 14, teal});
    if (run.relayWindow > 0) {
        const auto text = "Relay A primed  " + std::to_string(static_cast<int>(std::ceil(run.relayWindow))) + " s";
        Card(screen, {18, 18 + height + 9, 181, 29}, amber);
        screen.Text(text, {30, 18 + height + 15}, {font, 13, amber});
    }
    DrawHotbar(screen, run);
    if (size.x >= 590) {
        static const auto controls = std::string(KeyLabel(Control::Left)) + " / " + Prompt(Control::Right, "Move")
            + "    " + Prompt(Control::Jump, "Jump") + "    " + Prompt(Control::Interact, "Interact")
            + "    " + Prompt(Control::Drop, "Drop") + "    " + Prompt(Control::Flashlight, "Flashlight")
            + "    " + Prompt(Control::Map, "Map");
        screen.Text(controls, {22, size.y - 25}, {font, 13, muted});
    }
    if (run.hand && size.x >= 700) {
        auto held = std::string(cargoNames[*run.hand]);
        if (*run.hand == 0) held += "  " + std::to_string(static_cast<int>(std::ceil(run.canister * 100))) + "%";
        const TextStyle style{font, 13, pale};
        screen.Text(held, {size.x - screen.MeasureText(held, style).x - 22, size.y - 26}, style);
    }
}

std::array<gameui::Button, highestFloor + 1> LiftButtons(pxVec2 size, const Run& run, int currentFloor) {
    const double width = std::max(0.0, std::min(336.0, size.x - 36));
    const auto bounds = gameui::CenteredRow<liftControls.size()>(
        {(size.x - width) * .5, size.y * .5, width, std::min(47.0, size.y * .2)}, 54, 8);
    std::array<gameui::Button, liftControls.size()> buttons;
    for (std::size_t i = 0; i < buttons.size(); ++i) {
        const auto floor = static_cast<int>(i);
        const bool selected = floor == currentFloor;
        buttons[i] = {bounds[i], floorLabels[floor - lowestFloor],
                      !selected && run.LiftOnline() && floor <= run.LiftLimit(), selected};
    }
    return buttons;
}

void DrawLift(ScreenCanvas& screen, const Run& run, int currentFloor) {
    const auto size = screen.Size();
    screen.Rect({0, 0}, size, {6, 11, 20, 168});
    const double width = std::min(380.0, size.x - 24);
    const auto center = pxPoint{size.x * .5, size.y * .5};
    Card(screen, {center.x - width * .5, center.y - 95, width, 192}, teal);
    CenterText(screen, "ELEVATOR", {center.x, center.y - 66}, {font, 20, pale});
    const auto span = "Available floors  0 - " + std::to_string(run.LiftLimit());
    CenterText(screen, run.LiftOnline() ? std::string_view(span) : "Generator must be above 75%",
        {center.x, center.y - 28}, {font, 14, run.LiftOnline() ? teal : amber});
    for (const auto& button : LiftButtons(size, run, currentFloor)) gameui::DrawButton(screen, button, hudStyle);
    static const auto controls = "Click or press " + std::string(KeyLabel(liftControls.front())) + "-"
        + std::string(KeyLabel(liftControls.back())) + "    " + Prompt(Control::Interact, "Close");
    CenterText(screen, controls, {center.x, center.y + 72}, {font, 13, muted});
}

void DrawMap(ScreenCanvas& screen, const Run& run, Room current, int floor) {
    const auto size = screen.Size();
    screen.Rect({0, 0}, size, {7, 15, 25, 245});
    const auto title = "FACILITY MAP  /  FLOOR " + std::string(floorLabels[floor - lowestFloor]);
    screen.Text(title, {30, 25}, {font, 23, pale});
    static const auto controls = std::string(KeyLabel(Control::MapUp)) + " / " + Prompt(Control::MapDown, "Change floor")
        + "     " + Prompt(Control::Map, "Close");
    screen.Text(controls, {30, 59}, {font, 14, muted});
    if (size.x < 340 || size.y < 290) return;
    const double pitchX = std::min(210.0, size.x * .23);
    const double pitchY = std::min(160.0, size.y * .24);
    const double width = pitchX - 25;
    const double height = 52;
    const auto point = [&](Room room) -> pxPoint {
        return {size.x * .5 + pitchX * Info(room).x, size.y * .58 + pitchY * Info(room).z};
    };
    for (std::size_t i = 0; i < links.size(); ++i) {
        const auto& link = links[i];
        if (Info(link.from).floor != floor || Info(link.to).floor != floor) continue;
        const auto a = point(link.from);
        const auto b = point(link.to);
        const auto hue = link.lock == Lock::Free ? muted : link.lock == Lock::Power ? teal : amber;
        if (a.y == b.y) {
            screen.Rect({std::min(a.x, b.x) + width * .5, a.y - 1}, {std::abs(a.x - b.x) - width, 2}, hue);
        } else {
            screen.Rect({a.x - 1, std::min(a.y, b.y) + height * .5}, {2, std::abs(a.y - b.y) - height}, hue);
        }
        if (a.x == b.x && std::abs(a.y - b.y) > height + 22) {
            const auto name = "P-" + std::to_string(i + 1);
            screen.Text(name, {a.x + 8, (a.y + b.y) * .5 - 8}, {font, 12, hue});
        }
    }
    for (std::size_t i = 0; i < rooms.size(); ++i) {
        const auto room = static_cast<Room>(i);
        if (IsStairwell(room) || rooms[i].floor != floor) continue;
        const auto at = point(room);
        const auto color = room == current ? teal : run.visited[i] ? pale : muted;
        Card(screen, {at.x - width * .5, at.y - height * .5, width, height}, color);
        CenterText(screen, rooms[i].name, {at.x, at.y - 4}, {font, width < 92 ? 10.0 : 14.0, color});
        if (floor >= 0 && room == liftStops[static_cast<std::size_t>(floor)]) {
            CenterText(screen, "LIFT / STAIRS", {at.x, at.y + 13}, {font, 10, amber});
        } else if (room == Room::Utility) {
            CenterText(screen, "STAIRS TO 0", {at.x, at.y + 13}, {font, 10, amber});
        }
    }
    screen.Text("N  up    S  down    W  left    E  right", {30, size.y - 66}, {font, 13, pale});
    screen.Text("Blue  power door    Amber  key door", {30, size.y - 39}, {font, 13, muted});
}

void DrawMinimap(ScreenCanvas& screen, const Run& run, Room current) {
    const auto size = screen.Size();
    if (size.x < 640 || size.y < 260) return;
    const double left = size.x - 186;
    const double centerX = left + 82;
    const double centerY = 94;
    const int floor = Info(current).floor;
    Card(screen, {left, 18, 168, 120}, {55, 87, 104});
    static const auto title = Prompt(Control::Map, "Map");
    screen.Text(title, {left + 11, 25}, {font, 11, muted});
    CenterText(screen, "N", {centerX, 48}, {font, 11, pale});
    CenterText(screen, "S", {centerX, 122}, {font, 11, pale});
    CenterText(screen, "W", {left + 15, centerY}, {font, 11, pale});
    CenterText(screen, "E", {left + 152, centerY}, {font, 11, pale});
    const auto point = [&](Room room) -> pxPoint {
        return {centerX + 36 * Info(room).x, centerY + 25 * Info(room).z};
    };
    for (const auto& link : links) {
        if (Info(link.from).floor != floor || Info(link.to).floor != floor) continue;
        const auto a = point(link.from);
        const auto b = point(link.to);
        const auto hue = link.lock == Lock::Free ? muted : link.lock == Lock::Power ? teal : amber;
        screen.Rect({std::min(a.x, b.x), std::min(a.y, b.y)},
            {std::max(1.0, std::abs(a.x - b.x)), std::max(1.0, std::abs(a.y - b.y))}, hue);
    }
    for (std::size_t i = 0; i < rooms.size(); ++i) {
        const auto room = static_cast<Room>(i);
        if (IsStairwell(room) || rooms[i].floor != floor) continue;
        const auto position = point(room);
        const auto hue = room == current ? teal : run.visited[i] ? pale : pxColorRgba{75, 108, 123};
        screen.Rect({position.x - 7, position.y - 5}, {14, 10}, hue);
    }
}

void DrawSign(ScreenCanvas& screen, pxPoint world, std::string_view label, pxColorRgba color) {
    const auto at = screen.WorldToScreen(world);
    if (at.y < 161 || at.y > screen.Size().y - 70) return;
    const TextStyle style{font, 12, color};
    const auto width = screen.MeasureText(label, style).x + 14;
    gameui::Fill(screen, {at.x - width * .5, at.y - 9, width, 19}, {8, 15, 23, 226});
    CenterText(screen, label, at, style);
}

} // namespace pixie::facility

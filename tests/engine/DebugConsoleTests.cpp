#include "Check.hpp"
#include "DebugConsole.hpp"

using pixie::DebugConsole;
using pixie::Key;

namespace {
void Chord(DebugConsole& console) {
    console.KeyEvent(Key::F3, true);
    console.KeyEvent(Key::C, true);
    console.KeyEvent(Key::C, false);
    console.KeyEvent(Key::F3, false);
}
}

TEST(DebugShortcutsDoNotLeakOrChangeTheOtherPanel) {
    DebugConsole console(false, 0);
    CHECK(!console.KeyEvent(Key::A, true));
    CHECK(console.KeyEvent(Key::F3, true));
    CHECK(console.ShowsRates());
    console.KeyEvent(Key::F3, true, true);
    CHECK(console.ShowsRates());
    console.KeyEvent(Key::F3, false);
    Chord(console);
    CHECK(console.ShowsRates() && console.IsOpen());
    CHECK(console.KeyEvent(Key::Escape, true));
    CHECK(!console.IsOpen());
    console.KeyEvent(Key::F3, true);
    console.KeyEvent(Key::F3, false);
    CHECK(!console.ShowsRates());
    Chord(console);
    CHECK(console.IsOpen() && !console.ShowsRates());
    Chord(console);
    CHECK(!console.IsOpen() && !console.ShowsRates());
}

TEST(DebugCommandValidationKeepsIndependentSettings) {
    DebugConsole console(true, 100);
    CHECK(console.Execute("-fps-cap true 15"));
    CHECK(console.CurrentSettings().frameRateCap == 15 && console.CurrentSettings().vsync);
    CHECK(console.Execute(" -fps-cap\ttrue 60 "));
    CHECK(console.Execute("-vsync false"));
    CHECK(console.CurrentSettings().frameRateCap == 60 && !console.CurrentSettings().vsync);
    const char* invalid[] = {"", "-vsync", "-vsync 1", "-vsync True", "-vsync true extra",
        "-fps-cap true", "-fps-cap 60", "-fps-cap false 60", "-fps-cap true 14",
        "-fps-cap true 0", "-fps-cap true -60", "-fps-cap true 60.5", "-fps-cap true 60fps",
        "-fps-cap true 99999999999999999999", "-fps-cap true nan", "-fps-cap true inf",
        "-fps-cap true 60 extra", "-unknown true"};
    for (const char* command : invalid) {
        CHECK(!console.Execute(command));
        CHECK(console.CurrentSettings().frameRateCap == 60 && !console.CurrentSettings().vsync);
    }
    CHECK(console.Execute("-fps-cap false"));
    CHECK(console.Execute("-vsync true"));
    CHECK(console.CurrentSettings().frameRateCap == 0 && console.CurrentSettings().vsync);
}

TEST(DebugCommandEditingHandlesCaretHistoryPasteAndShortcutCharacter) {
    DebugConsole console(false, 0);
    console.Character('x');
    CHECK(console.Line().empty());
    console.KeyEvent(Key::F3, true);
    console.KeyEvent(Key::C, true);
    console.Character('c');
    console.KeyEvent(Key::C, false);
    console.KeyEvent(Key::F3, false);
    CHECK(console.Line().empty());
    console.Paste("-vsync falsX");
    console.KeyEvent(Key::Left, true);
    console.KeyEvent(Key::Delete, true);
    console.Character('e');
    CHECK(console.Line() == "-vsync false");
    console.KeyEvent(Key::Home, true);
    console.Character('!');
    console.KeyEvent(Key::Backspace, true);
    console.KeyEvent(Key::End, true);
    CHECK(console.Cursor() == console.Line().size());
    console.KeyEvent(Key::Enter, true);
    CHECK(!console.CurrentSettings().vsync && console.Line().empty());
    console.KeyEvent(Key::Up, true);
    CHECK(console.Line() == "-vsync false");
    console.KeyEvent(Key::Down, true);
    console.Paste("abc\n\r\t");
    console.Character(0xE9);
    CHECK(console.Line() == "abc");
    console.Paste(std::string(1000, 'x'));
    CHECK(console.Line().size() == 200 && console.Cursor() == 200);
    console.FocusLost();
    CHECK(console.KeyEvent(Key::A, true));
}

TEST(DebugConsoleListsCommandsVerticallyAndClearsWhenReopened) {
    DebugConsole console(true, 60);
    Chord(console);
    CHECK(console.Output().empty());
    CHECK(console.Execute("help"));
    CHECK(console.Output().size() == 7);
    CHECK(console.Output().front() == "> help");
    CHECK(console.Output()[3].find("-aa [analytic|off|default]") != std::string::npos);
    CHECK(console.Execute("-vsync false"));
    CHECK(console.Execute("-fps-cap true 120"));
    CHECK(console.Output().size() == 9);
    CHECK(console.Output()[7].find("VSync: off") != std::string::npos);
    CHECK(console.Output().back().find("FPS cap: 120 Hz") != std::string::npos);
    CHECK(console.KeyEvent(Key::PageUp, true) && console.OutputOffset() == 5);
    CHECK(console.Execute("cls"));
    CHECK(console.Output().empty() && console.OutputOffset() == 0);
    CHECK(console.Execute("-telemetry true"));
    CHECK(console.KeyEvent(Key::Escape, true));
    Chord(console);
    CHECK(console.IsOpen() && console.Output().empty());
    CHECK(console.CurrentSettings().frameRateCap == 120 && console.CurrentSettings().telemetry == true);
}

TEST(DebugAntialiasingCommandsOverrideAndRestoreTheProjectDefault) {
    DebugConsole console(false, 60);
    CHECK(!console.Execute("-aa off"));
    CHECK(!console.CurrentSettings().polygonAntialiasing);
    console.SetProjectAntialiasing(true);
    CHECK(console.Execute("-aa"));
    CHECK(console.Output().back().find("analytic (project default)") != std::string::npos);
    CHECK(console.Execute("-aa off"));
    CHECK(console.CurrentSettings().polygonAntialiasing == false);
    CHECK(!console.Execute("-aa msaa"));
    CHECK(console.CurrentSettings().polygonAntialiasing == false);
    CHECK(console.Execute("-aa analytic"));
    CHECK(console.CurrentSettings().polygonAntialiasing == true);
    CHECK(console.Execute("-aa default"));
    CHECK(!console.CurrentSettings().polygonAntialiasing);
    CHECK(console.Execute("cls"));
    CHECK(console.Output().empty());
    console.SetProjectAntialiasing(false);
    CHECK(console.Execute("-aa"));
    CHECK(console.Output().back().find("off (project default)") != std::string::npos);
}

TEST(DebugConsoleWithoutAProviderOnlyAcceptsHostControls) {
    DebugConsole console(false, 60);
    CHECK(!console.Execute("pause"));
    CHECK(!console.Execute("spawn example"));
    CHECK(!console.Execute("timescale 2"));
    CHECK(console.Output().back().find("Unknown command") != std::string::npos);
    CHECK(console.Execute("-telemetry true"));
    CHECK(console.CurrentSettings().telemetry == true);
    CHECK(console.Execute("-telemetry false"));
    CHECK(console.CurrentSettings().telemetry == false);
}

#ifdef PIXIE_DEVELOPMENT
TEST(DebugConsoleExtendsHelpAndForwardsOnlyNonHostCommands) {
    class Provider final : public pixie::PlayerDebug {
    public:
        bool Execute(std::string_view line, std::string& output) override {
            ++calls;
            last = line;
            if (line == "list") {
                output = std::string(10000, 'x');
                return true;
            }
            if (line == "invalid") {
                output = "Invalid argument";
                return false;
            }
            output = "Created\r\nId:\t42\nName: \x01\xff\n";
            return true;
        }
        std::string Help() const override { return "  spawn <name>\n  list"; }
        bool Paused() const override { return false; }
        double TimeScale() const override { return 1; }
        int calls = 0;
        std::string last;
    } provider;
    DebugConsole console(false, 60);
    console.SetPlayerDebug(provider);
    CHECK(console.Execute("help"));
    CHECK(console.Output().size() == 9 && console.Output()[7] == "  spawn <name>");
    CHECK(console.Output().back() == "  list");
    CHECK(console.Execute("-vsync true"));
    CHECK(!console.Execute("-vsync invalid"));
    CHECK(console.Execute("cls"));
    CHECK(provider.calls == 0);
    Chord(console);
    console.Paste("spawn \"test actor\"");
    console.KeyEvent(Key::Enter, true);
    CHECK(provider.calls == 1 && provider.last == "spawn \"test actor\"");
    CHECK(console.Output().size() == 4 && console.Output()[1] == "Created" &&
          console.Output()[2] == "Id: 42" && console.Output()[3] == "Name: ??");
    CHECK(!console.Execute("invalid"));
    CHECK(console.Output().back() == "Invalid argument");
    CHECK(console.Execute("list"));
    CHECK(console.Output().size() <= 120 && console.Output().back() == "[output truncated]");
    CHECK(console.KeyEvent(Key::PageUp, true) && console.OutputOffset() == 5);
    CHECK(console.Execute("cls") && console.Output().empty() && console.OutputOffset() == 0);
}

TEST(DebugConsoleRejectsUnsafePastesBeforeAnyPartCanExecute) {
    class Provider final : public pixie::PlayerDebug {
    public:
        bool Execute(std::string_view line, std::string&) override {
            last = line;
            return true;
        }
        std::string Help() const override { return {}; }
        bool Paused() const override { return false; }
        double TimeScale() const override { return 1; }
        std::string last;
    } provider;
    DebugConsole console(false, 60);
    console.SetPlayerDebug(provider);
    Chord(console);
    console.Paste("spawn a");
    console.KeyEvent(Key::Left, true);
    const std::string invalid[] = {"b\nc", "b\rc", "b\tc", "b\xc3\xa9", std::string(194, 'b')};
    for (const auto& text : invalid) {
        console.Paste(text);
        CHECK(console.Line() == "spawn a" && console.Cursor() == 6);
        CHECK(!console.Output().empty() && console.Output().back().starts_with("Paste rejected"));
        console.KeyEvent(Key::Enter, true);
        CHECK(provider.last.empty() && console.Line() == "spawn a");
    }
    console.Paste(std::string(193, 'b'));
    console.KeyEvent(Key::Enter, true);
    CHECK(provider.last == "spawn " + std::string(193, 'b') + "a");
    provider.last.clear();
    console.Paste("pause\nresume");
    console.KeyEvent(Key::KeypadEnter, true);
    CHECK(provider.last.empty() && console.Line().empty());
    console.KeyEvent(Key::Down, true);
    console.Paste("pause");
    console.KeyEvent(Key::Enter, true);
    CHECK(provider.last == "pause");
}
#endif

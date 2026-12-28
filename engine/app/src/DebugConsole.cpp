#include "DebugConsole.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <utility>
#include <vector>

namespace pixie {
namespace {

std::vector<std::string_view> Words(std::string_view text) {
    std::vector<std::string_view> words;
    while (!text.empty()) {
        const auto start = text.find_first_not_of(" \t\r\n");
        if (start == std::string_view::npos) break;
        text.remove_prefix(start);
        const auto end = text.find_first_of(" \t\r\n");
        words.push_back(text.substr(0, end));
        if (end == std::string_view::npos) break;
        text.remove_prefix(end);
    }
    return words;
}

enum class Action { Help, Clear, Vsync, FrameCap, Telemetry, Antialiasing };
struct CommandDefinition {
    std::string_view name;
    std::string_view usage;
    Action action;
};

constexpr std::array kCommands{
    CommandDefinition{"help", "help", Action::Help},
    CommandDefinition{"cls", "cls", Action::Clear},
    CommandDefinition{"-aa", "-aa [analytic|off|default]", Action::Antialiasing},
    CommandDefinition{"-vsync", "-vsync true|false", Action::Vsync},
    CommandDefinition{"-fps-cap", "-fps-cap true <15+>|false", Action::FrameCap},
    CommandDefinition{"-telemetry", "-telemetry true|false", Action::Telemetry},
};

std::optional<bool> ReadToggle(std::string_view text) {
    if (text == "true") return true;
    if (text == "false") return false;
    return std::nullopt;
}

std::string_view AntialiasingMode(bool enabled) { return enabled ? "analytic" : "off"; }

} // namespace

bool DebugConsole::KeyEvent(Key key, bool down, bool repeat) {
    if (key == Key::F3) {
        if (!down) {
            f3Held_ = false;
        } else if (!repeat && !f3Held_) {
            f3Held_ = true;
            ratesBeforeF3_ = showsRates_;
            showsRates_ = !showsRates_;
        }
        return true;
    }
    if (key == Key::C && f3Held_) {
        if (down && !repeat) {
            // A chord opens the command bar without also changing the read-only panel.
            showsRates_ = ratesBeforeF3_;
            open_ = !open_;
            if (open_) ClearOutput();
        }
        return true;
    }
    if (!open_) return false;
    if (!down) return true;
#ifdef PIXIE_DEVELOPMENT
    const auto previousLength = line_.size();
#endif
    switch (key) {
    case Key::Escape: open_ = false; break;
    case Key::Enter:
    case Key::KeypadEnter:
        if (!repeat) {
#ifdef PIXIE_DEVELOPMENT
            if (pasteRejected_) {
                AppendOutput("Edit or clear the line after a rejected paste.");
                break;
            }
#endif
            Execute(line_);
            previous_ = line_;
            line_.clear();
            cursor_ = 0;
        }
        break;
    case Key::Backspace:
        if (cursor_ > 0) line_.erase(--cursor_, 1);
        break;
    case Key::Delete:
        if (cursor_ < line_.size()) line_.erase(cursor_, 1);
        break;
    case Key::Left: if (cursor_ > 0) --cursor_; break;
    case Key::Right: if (cursor_ < line_.size()) ++cursor_; break;
    case Key::Home: cursor_ = 0; break;
    case Key::End: cursor_ = line_.size(); break;
    case Key::Up: line_ = previous_; cursor_ = line_.size(); break;
    case Key::Down: line_.clear(); cursor_ = 0; break;
    case Key::PageUp: outputOffset_ = std::min(output_.size(), outputOffset_ + 5); break;
    case Key::PageDown: outputOffset_ -= std::min(outputOffset_, std::size_t{5}); break;
    default: break;
    }
#ifdef PIXIE_DEVELOPMENT
    if (line_.size() != previousLength || key == Key::Up || key == Key::Down) pasteRejected_ = false;
#endif
    return true;
}

void DebugConsole::Character(unsigned int codepoint) {
    // GLFW emits a character for the chord's C as well. It is a shortcut, not command text.
    // Commands use printable ASCII; do not keep partial UTF-8 sequences in this small text editor.
    if (open_ && !f3Held_ && codepoint >= 32 && codepoint <= 126 && line_.size() < kMaxLength) {
        line_.insert(cursor_++, 1, static_cast<char>(codepoint));
#ifdef PIXIE_DEVELOPMENT
        pasteRejected_ = false;
#endif
    }
}

void DebugConsole::Paste(std::string_view text) {
#ifdef PIXIE_DEVELOPMENT
    if (playerDebug_ && open_ && !f3Held_) {
        // Never turn a different command into a valid mutation by filtering or clipping.
        if (text.size() > kMaxLength - line_.size()) {
            pasteRejected_ = true;
            AppendOutput(std::format("Paste rejected: command exceeds {} characters.", kMaxLength));
            return;
        }
        if (std::ranges::any_of(text, [](unsigned char c) { return c < 32 || c > 126; })) {
            pasteRejected_ = true;
            AppendOutput("Paste rejected: use one line of printable ASCII.");
            return;
        }
    }
#endif
    for (const unsigned char character : text) Character(character);
}

void DebugConsole::AppendOutput(std::string line) {
    constexpr std::size_t kMaxOutputRows = 120;
    // The overlay font only has glyphs for printable ASCII.
    for (auto& character : line) {
        if (character == '\t') character = ' ';
        if (character < 32 || character > 126) character = '?';
    }
    if (output_.size() == kMaxOutputRows) output_.pop_front();
    output_.push_back(std::move(line));
    outputOffset_ = 0;
}

#ifdef PIXIE_DEVELOPMENT
void DebugConsole::AppendDebugText(std::string_view text) {
    // Leave room for the prompt and built-in help even on a very large reply.
    constexpr std::size_t kMaxRows = 100;
    constexpr std::size_t kColumns = 64;
    for (std::size_t row = 0; !text.empty(); ++row) {
        if (row == kMaxRows) {
            AppendOutput("[output truncated]");
            return;
        }
        const auto segment = text.substr(0, kColumns + 1);
        const auto newline = segment.find_first_of("\r\n");
        if (newline != std::string_view::npos) {
            AppendOutput(std::string(segment.substr(0, newline)));
            text.remove_prefix(newline);
            text.remove_prefix(text.starts_with("\r\n") ? 2 : 1);
        } else if (text.size() <= kColumns) {
            AppendOutput(std::string(text));
            return;
        } else {
            const auto space = segment.rfind(' ');
            const bool wrapAtSpace = space != std::string_view::npos && space >= kColumns / 2;
            const auto count = wrapAtSpace ? space : kColumns;
            AppendOutput(std::string(segment.substr(0, count)));
            text.remove_prefix(count + (wrapAtSpace ? 1 : 0));
        }
    }
}
#endif

void DebugConsole::ClearOutput() {
    output_.clear();
    outputOffset_ = 0;
}

bool DebugConsole::Execute(std::string_view command) {
    const auto words = Words(command);
    if (words.empty()) return false;
    const auto entry = std::ranges::find(kCommands, words[0], &CommandDefinition::name);
    const auto record = [&](std::string_view result) {
        AppendOutput(std::format("> {} | {}", command.substr(0, kMaxLength), result));
    };
    if (entry == kCommands.end()) {
#ifdef PIXIE_DEVELOPMENT
        if (playerDebug_) {
            AppendOutput(std::format("> {}", command.substr(0, kMaxLength)));
            try {
                std::string output;
                const bool success = playerDebug_->Execute(command, output);
                if (output.empty()) AppendOutput(success ? "OK" : "Unknown command. Type help.");
                else AppendDebugText(output);
                return success;
            } catch (...) {
                // Do not propagate a provider exception through GLFW's key callback.
                AppendOutput("Debug command failed.");
                return false;
            }
        }
#endif
        record("Unknown command. Type help.");
        return false;
    }

    switch (entry->action) {
    case Action::Help:
        if (words.size() == 1) {
            AppendOutput("> help");
            for (const auto& item : kCommands) AppendOutput(std::format("  {}", item.usage));
#ifdef PIXIE_DEVELOPMENT
            if (playerDebug_) {
                try {
                    AppendDebugText(playerDebug_->Help());
                } catch (...) {
                    AppendOutput("Debug help unavailable.");
                    return false;
                }
            }
#endif
            return true;
        }
        break;
    case Action::Clear:
        if (words.size() == 1) {
            ClearOutput();
            return true;
        }
        break;
    case Action::Vsync:
    case Action::Telemetry:
        if (words.size() == 2) {
            if (const auto enabled = ReadToggle(words[1])) {
                if (entry->action == Action::Vsync) {
                    settings_.vsync = *enabled;
                    record(std::format("VSync: {}", *enabled ? "on" : "off"));
                } else {
                    settings_.telemetry = *enabled;
                    record(std::format("CPU telemetry: {}", *enabled ? "on" : "off"));
                }
                return true;
            }
        }
        break;
    case Action::FrameCap:
        if (words.size() == 2 && words[1] == "false") {
            settings_.frameRateCap = 0;
            record("FPS cap: off");
            return true;
        }
        if (words.size() == 3 && words[1] == "true") {
            int rate = 0;
            const auto text = words[2];
            const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), rate);
            if (error == std::errc{} && end == text.data() + text.size() && rate >= 15) {
                settings_.frameRateCap = rate;
                record(std::format("FPS cap: {} Hz", rate));
                return true;
            }
        }
        break;
    case Action::Antialiasing:
        if (!projectAntialiasing_.has_value()) {
            record("This app has no polygon AA setting.");
            return false;
        }
        if (words.size() == 2) {
            if (words[1] == "default") settings_.polygonAntialiasing.reset();
            else if (words[1] == "off") settings_.polygonAntialiasing = false;
            else if (words[1] == "analytic" || words[1] == "on") settings_.polygonAntialiasing = true;
            else break;
        } else if (words.size() != 1) {
            break;
        }
        record(std::format("Polygon AA: {}{}", AntialiasingMode(settings_.polygonAntialiasing.value_or(*projectAntialiasing_)),
                           settings_.polygonAntialiasing.has_value() ? "" : " (project default)"));
        return true;
    }
    record(std::format("Usage: {}", entry->usage));
    return false;
}

} // namespace pixie

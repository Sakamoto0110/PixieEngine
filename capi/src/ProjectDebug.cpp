#include "pixie/runtime/ProjectDebug.hpp"
#include "WorldCommands.hpp"

namespace pixie {
namespace {
using dev::Json;
using dev::Reject;

std::string_view Trim(std::string_view text) {
    constexpr auto whitespace = " \t\r\n";
    const auto start = text.find_first_not_of(whitespace);
    if (start == text.npos) return {};
    return text.substr(start, text.find_last_not_of(whitespace) - start + 1);
}

std::string Word(std::string_view& text) {
    if (text.empty()) Reject("Missing argument. Type help.");
    const auto end = text.find_first_of(" \t\r\n");
    std::string word(text.substr(0, end));
    text = end == text.npos ? std::string_view{} : Trim(text.substr(end));
    return word;
}

// Aliases only translate syntax. The shared handlers own validation, mutations and results.
Json ExecuteLine(dev::WorldCommands& commands, std::string_view args) {
    const auto name = Word(args);
    auto params = Json::object();
    if (name.starts_with("world.")) {
        if (!args.empty()) params = Json::parse(args);
        if (!params.is_object()) Reject("Expected a JSON object of command arguments.");
        return commands.ExecuteWorld(name, params);
    }

    auto method = name;
    if (name == "spawn") {
        method = "create";
        if (!args.empty()) params["name"] = args;
        args = {};
    } else if (name == "inspect" || name == "destroy" || name == "rename" || name == "add" ||
               name == "remove" || name == "get" || name == "set") {
        params["id"] = Word(args);
        if (name == "inspect") method = "entity";
        if (name == "rename") {
            if (args.empty()) Reject("Expected a new name.");
            params["name"] = args;
            args = {};
        } else if (name == "add" || name == "remove") {
            method += "_component";
            params["type"] = Word(args);
        } else if (name == "get" || name == "set") {
            params["field"] = Word(args);
            if (name == "set") {
                params["value"] = Json::parse(args);
                args = {};
            }
        }
    } else if (name == "entities") {
        params["limit"] = 20;
        if (!args.empty()) params["offset"] = Json::parse(Word(args));
        if (!args.empty()) params["limit"] = Json::parse(Word(args));
    } else if (name == "type") {
        params["name"] = Word(args);
    } else if (name == "time-scale") {
        method = "time_scale";
        params["value"] = Json::parse(Word(args));
    } else if (name == "step") {
        if (!args.empty()) params["count"] = Json::parse(Word(args));
    } else if (name == "lighting") {
        method = "lighting_debug";
        if (!args.empty()) params["flags"] = Json::parse(Word(args));
    } else if (name != "stats" && name != "types" && name != "pause" && name != "resume") {
        Reject("Unknown command. Type help.");
    }
    if (!args.empty()) Reject("Unexpected arguments. Type help.");
    return commands.ExecuteWorld("world." + method, params);
}
} // namespace

ProjectDebug::ProjectDebug(ProjectSession& session) : commands_(std::make_unique<dev::WorldCommands>(session)) {}
ProjectDebug::~ProjectDebug() = default;
bool ProjectDebug::Paused() const { return commands_->view.session.IsPaused(); }
double ProjectDebug::TimeScale() const { return commands_->view.session.TimeScale(); }

std::string ProjectDebug::Help() const {
    return "stats | entities [offset] [limit] | inspect <id>\n"
           "types | type <name>\n"
           "spawn [name] | rename <id> <name> | destroy <id>\n"
           "add/remove <id> <type> | lighting [0..15]\n"
           "get <id> Type.field | set <id> Type.field <JSON>\n"
           "pause | resume | step [count] | time-scale <0.01..8>\n"
           "world.<method> [JSON object] | IDs are 16 hex digits";
}

bool ProjectDebug::Execute(std::string_view line, std::string& output) {
    if (commands_->owner != std::this_thread::get_id()) {
        output = "Player commands require the owner thread.";
        return false;
    }
    commands_->mutationStarted = false;
    try {
        auto& session = commands_->view.session;
        if (!session.GetTelemetry() || session.Mode() != SessionMode::Play) Reject("Player session is not running.");
        if (line.size() > 65536 || line.find('\0') != line.npos) Reject("Invalid command line.");
        output = ExecuteLine(*commands_, Trim(line)).dump();
        return true;
    } catch (const std::exception& error) {
        output = commands_->mutationStarted ? "Command may have applied. " : "";
        output += error.what();
        return false;
    }
}
} // namespace pixie

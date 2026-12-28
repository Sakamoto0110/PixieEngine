#include "pixie/dev/Dispatcher.hpp"
#include "pixie/dev/GameCommands.hpp"
#include "WorldCommands.hpp"
#include "pixie/runtime/InputTriggers.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <limits>
#include <stdexcept>
#include <thread>
#include <vector>

namespace pixie::dev {
namespace {
int InputInteger(const Json& p, const char* name, int min, int max) {
    if (!p.contains(name)) Reject(std::format("missing {}", name));
    return Integer(p[name], min, max);
}
constexpr std::size_t kMaxPendingTriggers = 1024;

InputEvent TriggerEvent(const Json& p) {
    const auto kind = String(p, "kind");
    const auto found = std::find(kTriggerKinds.begin(), kTriggerKinds.end(), kind);
    if (found == kTriggerKinds.end()) Reject("unknown trigger event kind");
    const auto modifiers = [&] {
        return p.contains("modifiers") ? static_cast<InputModifiers>(Integer(p["modifiers"], 0, 63)) : InputModifiers::None;
    };
    const auto position = [&] { return pxPoint(Number(p, "x"), Number(p, "y")); };
    const auto delta = [&] { return pxVec2(Number(p, "dx"), Number(p, "dy")); };
    const auto edge = [&](bool allowRepeat) {
        const auto action = String(p, "edge");
        if (action == "release") return InputAction::Release;
        if (action == "press") return InputAction::Press;
        if (allowRepeat && action == "repeat") return InputAction::Repeat;
        Reject(allowRepeat ? "edge must be press, release, or repeat" : "edge must be press or release");
    };
    switch (static_cast<TriggerType>(found - kTriggerKinds.begin())) {
    case TriggerType::Key:
        return KeyEvent{static_cast<Key>(InputInteger(p, "code", 0, Input::kKeyCount - 1)), edge(true), modifiers(),
            p.contains("scan_code") ? Integer(p["scan_code"], 0, (std::numeric_limits<int>::max)()) : 0};
    case TriggerType::MouseButton:
        return MouseButtonEvent{static_cast<MouseButton>(InputInteger(p, "code", 0, Input::kButtonCount - 1)),
            edge(false), modifiers(), position()};
    case TriggerType::MouseMove: return MouseMoveEvent{position(), delta(), modifiers()};
    case TriggerType::Scroll: return MouseScrollEvent{delta(), position(), modifiers()};
    case TriggerType::Text: {
        const int code = InputInteger(p, "code", 0, 0x10FFFF);
        if (code >= 0xD800 && code <= 0xDFFF) Reject("text code must be a Unicode scalar value");
        return TextInputEvent{static_cast<char32_t>(code)};
    }
    case TriggerType::Focus: return InputFocusEvent{Boolean(p, "focused")};
    case TriggerType::FramebufferResize:
        return FramebufferResizeEvent{{InputInteger(p, "width", 0, 16384), InputInteger(p, "height", 0, 16384)}};
    case TriggerType::JoystickConnection:
        return JoystickConnectionEvent{InputInteger(p, "code", 0, 15), Boolean(p, "connected")};
    }
    Reject("unknown trigger event kind");
}
Json EngineIdentity() {
    const auto length = pixie_sdk_identity(nullptr, 0);
    if (length <= 0 || length > PIXIE_SDK_IDENTITY_MAX_LENGTH)
        Reject("native SDK identity query failed or exceeded its byte limit", PIXIE_ERROR_INTERNAL);
    // A nonzero sentinel detects a missing terminator rather than supplying one for the query.
    std::vector<char> text(static_cast<std::size_t>(length) + 1, '\1');
    if (pixie_sdk_identity(text.data(), static_cast<int32_t>(text.size())) != length || text.back() != '\0' ||
        std::find(text.begin(), text.end() - 1, '\0') != text.end() - 1)
        Reject("native SDK identity read failed, changed length or lacked its terminator", PIXIE_ERROR_INTERNAL);
    std::vector<std::set<std::string>> keys;
    const auto callback = [&](int depth, Json::parse_event_t event, Json& value) {
        if (depth > 16) Reject("native SDK identity JSON exceeds its nesting limit", PIXIE_ERROR_INTERNAL);
        if (event == Json::parse_event_t::object_start) keys.emplace_back();
        else if (event == Json::parse_event_t::key) {
            if (keys.empty() || !keys.back().insert(value.get<std::string>()).second)
                Reject("native SDK identity JSON has duplicate keys", PIXIE_ERROR_INTERNAL);
        } else if (event == Json::parse_event_t::object_end) keys.pop_back();
        return true;
    };
    auto identity = Json::parse(text.begin(), text.end() - 1, callback, false);
    if (identity.is_discarded() || !identity.is_object())
        Reject("native SDK identity JSON is malformed", PIXIE_ERROR_INTERNAL);
    const auto matches = [&](const char* name, uint64_t expected) {
        const auto field = identity.find(name);
        return field != identity.end() && field->is_number_unsigned() && field->get<uint64_t>() == expected;
    };
    const auto bits = pixie_capabilities();
    const auto capabilities = identity.find("capabilities");
    if (!matches("schemaVersion", PIXIE_SDK_IDENTITY_SCHEMA) ||
        !matches("cApiVersion", static_cast<uint64_t>(pixie_api_version())) ||
        !matches("moduleIdentityContract", PIXIE_MODULE_IDENTITY_CONTRACT) ||
        !matches("capabilityBits", bits) || capabilities == identity.end() || !capabilities->is_object())
        Reject("native SDK identity schema/API/capabilities disagree with the runtime", PIXIE_ERROR_INTERNAL);
    const auto agrees = [&](const char* name, uint64_t bit) {
        const auto field = capabilities->find(name);
        return field != capabilities->end() && field->is_boolean() && field->get<bool>() == ((bits & bit) != 0);
    };
    if (!agrees("moduleLoading", PIXIE_CAPABILITY_MODULE_LOADING) ||
        !agrees("nativeAutomation", PIXIE_CAPABILITY_NATIVE_AUTOMATION) ||
        !agrees("candidateAuthoring", PIXIE_CAPABILITY_CANDIDATE_AUTHORING))
        Reject("native SDK identity capability fields disagree with the runtime", PIXIE_ERROR_INTERNAL);
    if ((bits & PIXIE_CAPABILITY_NATIVE_AUTOMATION) == 0)
        Reject("native automation is unavailable in the selected runtime", PIXIE_ERROR_NOT_FOUND);
    return identity; // The authoritative C1 object is forwarded without reconstructing its fields.
}
Json Error(const Json& id, int rpc, const Failure& error, uint64_t sequence, uint64_t generation) {
    return {{"jsonrpc", "2.0"}, {"id", id}, {"error", {{"code", rpc}, {"message", error.what()},
        {"data", {{"pixie_result", error.result}, {"pixie_last_error", error.what()},
            {"possibly_applied", error.possiblyApplied}, {"sequence", sequence}, {"generation", generation}}}}}};
}
} // namespace

struct WorldDispatcher::Impl : WorldCommands {
    bool hello = false;
    bool nextRenderAlphaOne = false;
    uint64_t sequence = 0;
    bool exposeGameCommands = false;
    GameCommands commands;
    std::optional<uint64_t> gameRevision;
    explicit Impl(ProjectSession& session, bool exposeGame) : WorldCommands(session), exposeGameCommands(exposeGame) {}
    void RefreshGameCommands() {
        const auto revision = view.session.WorldRevision();
        if (!exposeGameCommands || gameRevision == revision) return;
        GameCommands next;
        if (auto* game = dynamic_cast<GameCommandProvider*>(&view.session.GetProject())) game->RegisterGameCommands(next);
        commands = std::move(next);
        gameRevision = revision;
    }
    Json Execute(const std::string& method, const Json& p) {
        if (method == "world.hello") {
            hello = false;
            auto identity = EngineIdentity();
            Json value{{"protocol_version", 1}, {"pixie_api_version", pixie_api_version()}, {"session", nonce},
                {"project", Text([&](char* b, int n) { return pixie_project_name(S(), b, n); })}, {"stats", Stats()},
                {"engine", std::move(identity)},
                {"capabilities", {{"world", true}, {"inspector", false}, {"capture", false}, {"transport", false}, {"save", false}}}};
            RefreshGameCommands();
            if (!commands.Empty()) value["game_commands"] = commands.Describe();
            hello = true;
            return value;
        }
        if (!hello) Reject("world.hello must be the first call");
        if (method.starts_with("game.")) {
            RefreshGameCommands();
            const auto tick = view.session.GetWorld().Steps();
            const GameCommands::Handler* handler = nullptr;
            try {
                if (method == "game.dev.describe" && !commands.Empty())
                    return {{"tick", tick}, {"value", {{"commands", commands.Describe(p)}}}};
                handler = commands.Find(method, p);
            } catch (const std::invalid_argument& error) {
                Reject(error.what(), PIXIE_ERROR_ARGUMENT, -32602);
            }
            if (!handler) Reject("unknown or unavailable game command", PIXIE_ERROR_NOT_FOUND, -32601);
            mutationStarted = true;
            try {
                auto result = (*handler)(view.session, p);
                if (!result.is_object()) throw std::runtime_error("game command handler returned a non-object result");
                result["tick"] = view.session.GetWorld().Steps();
                return result;
            } catch (const CommandArgumentError& error) {
                mutationStarted = false;
                Reject(error.what(), PIXIE_ERROR_ARGUMENT, -32602);
            }
        }
        if (method == "world.prepare_capture") {
            nextRenderAlphaOne = true;
            return {{"alpha", 1.0}, {"pending_next_render", true}};
        }
        if (method == "world.trigger_post") {
            if (view.session.Mode() != SessionMode::Play) Reject("enter Play before posting trigger events");
            auto event = TriggerEvent(p);
            if (!view.session.GetWorld().Triggers().TryPost(std::move(event), kMaxPendingTriggers))
                Reject("trigger queue is full; advance the World before posting more events", PIXIE_ERROR_BUFFER);
            mutationStarted = true;
            return {{"queued_for_step", true}, {"tick", view.session.GetWorld().Steps()}};
        }
        if (method == "world.key" || method == "world.mouse_button" || method == "world.cursor" || method == "world.scroll") {
            if (method == "world.key" || method == "world.mouse_button") {
                const bool key = method == "world.key";
                const auto code = key ? "key" : "button";
                if (!p.contains(code)) Reject("missing input code");
                const int value = Integer(p[code], key ? 32 : 0, key ? 348 : 7);
                const bool down = Boolean(p, "down");
                mutationStarted = true;
                Check(key ? pixie_input_key(S(), value, down ? 1 : 0) : pixie_input_mouse_button(S(), value, down ? 1 : 0));
            } else {
                const double x = Number(p, method == "world.scroll" ? "dx" : "x");
                const double y = Number(p, method == "world.scroll" ? "dy" : "y");
                mutationStarted = true;
                Check(method == "world.scroll" ? pixie_input_scroll(S(), x, y) : pixie_input_cursor(S(), x, y));
            }
            return {{"queued_for_step", true}};
        }
        if (method == "world.advance" || method == "world.play" || method == "world.stop" || method == "world.reset") {
            const auto before = Stats();
            if (method == "world.advance") {
                const double seconds = Number(p, "seconds");
                if (seconds < 0 || seconds > 10) Reject("advance seconds outside 0..10");
                mutationStarted = true;
                // FixedStepper clamps scaled frame time at .25s. Chunk before scaling to
                // preserve requested duration at every accepted native time scale.
                const double chunk = 0.125 / before["time_scale"].get<double>();
                double remaining = seconds;
                while (remaining > 0) {
                    const double delta = std::min(chunk, remaining);
                    Check(pixie_session_advance(S(), delta)); remaining -= delta;
                }
            } else {
                mutationStarted = true;
                ++generation;
                if (method == "world.play") Check(pixie_session_play(S()));
                else if (method == "world.stop") Check(pixie_session_stop(S()));
                else Check(pixie_session_reset(S()));
            }
            return StepResult(before);
        }
        return ExecuteWorld(method, p);
    }
};

WorldDispatcher::WorldDispatcher(ProjectSession& session) : WorldDispatcher(session, false) {}
WorldDispatcher::WorldDispatcher(ProjectSession& session, bool exposeGameCommands) : impl_(std::make_unique<Impl>(session, exposeGameCommands)) {}
WorldDispatcher::~WorldDispatcher() = default;

std::optional<double> WorldDispatcher::ConsumeRenderAlpha() {
    if (std::this_thread::get_id() != impl_->owner) throw std::logic_error("render alpha requires the owner thread");
    if (!impl_->nextRenderAlphaOne) return std::nullopt;
    impl_->nextRenderAlphaOne = false;
    return 1.0;
}

std::string WorldDispatcher::Dispatch(std::string_view request) {
    // Rejection here must not race with any owner-thread dispatcher state.
    if (std::this_thread::get_id() != impl_->owner) {
        const Failure e(PIXIE_ERROR_ARGUMENT, "development dispatch requires the owner thread");
        SetNativeError(e.result, e.what());
        return Error(nullptr, -32600, e, 0, 0).dump();
    }
    Json id = nullptr;
    bool notification = false;
    int rpc = -32600;
    impl_->mutationStarted = false;
    try {
        if (request.size() > kMaxRequestBytes) Reject("development request exceeds 64 KiB");
        // Bound nesting before the JSON parser recurses. Count only outside strings.
        int depth = 0;
        bool inString = false, escape = false;
        for (const char c : request) {
            if (escape) { escape = false; continue; }
            if (inString && c == '\\') { escape = true; continue; }
            if (c == '"') inString = !inString;
            if (!inString && (c == '{' || c == '[') && ++depth > 32) Reject("JSON nesting exceeds 32");
            if (!inString && (c == '}' || c == ']')) --depth;
        }
        rpc = -32700;
        const auto input = Json::parse(request, nullptr, false);
        if (input.is_discarded()) Reject("invalid JSON");
        rpc = -32600;
        if (!input.is_object() || input.value("jsonrpc", Json(nullptr)) != "2.0" || !input.contains("method") || !input["method"].is_string()) Reject("invalid JSON-RPC 2.0 request");
        if (input.contains("id")) {
            if (!input["id"].is_string() && !input["id"].is_number_integer() && !input["id"].is_null()) Reject("invalid JSON-RPC id");
            id = input["id"];
        } else notification = true;
        ++impl_->sequence;
        rpc = -32602;
        const auto params = input.value("params", Json::object());
        if (!params.is_object()) Reject("params must be an object");
        if (!impl_->view.session.GetTelemetry()) Reject("session has not started");
        const auto method = String(input, "method");
        rpc = -32000;
        if (!method.starts_with("world.") && !(impl_->exposeGameCommands && method.starts_with("game."))) {
            rpc = -32601; Reject("method is unavailable on this dispatcher", PIXIE_ERROR_NOT_FOUND);
        }
        auto value = impl_->Execute(method, params);
        Json response{{"jsonrpc", "2.0"}, {"id", id}, {"result", {{"value", value}, {"session", impl_->nonce},
            {"sequence", impl_->sequence}, {"generation", impl_->generation}}}};
        auto output = response.dump();
        // Serialization can exceed the response limit after a write. Preserve the mutation
        // disposition in the error so callers can read back state without repeating it.
        if (output.size() >= static_cast<std::size_t>(kResponseCapacity))
            throw Failure(PIXIE_ERROR_BUFFER, "response exceeds 4 MiB; do not retry mutations", impl_->mutationStarted);
        return notification ? std::string{} : output;
    } catch (const Failure& failure) {
        auto e = failure;
        e.possiblyApplied = e.possiblyApplied || impl_->mutationStarted;
        SetNativeError(e.result, e.what());
        return notification ? std::string{} : Error(id, e.rpcCode != 0 ? e.rpcCode : rpc, e, impl_->sequence, impl_->generation).dump();
    } catch (const std::exception& exception) {
        const Failure e(PIXIE_ERROR_INTERNAL, exception.what(), impl_->mutationStarted);
        SetNativeError(e.result, e.what());
        return notification ? std::string{} : Error(id, -32603, e, impl_->sequence, impl_->generation).dump();
    }
}
} // namespace pixie::dev

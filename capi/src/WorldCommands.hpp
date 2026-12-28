#pragma once

// Internal player operations shared by the interactive console and the private channel.
// No transport, handshake, filesystem or project-save operation belongs here.
#include "Session.hpp"
#include "DevError.hpp"
#include <nlohmann/json.hpp>
#include <array>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

namespace pixie::dev {
using Json = nlohmann::json;
constexpr int kMaxText = 1024 * 1024;
struct Failure : std::runtime_error {
    PixieResult result;
    bool possiblyApplied = false;
    int rpcCode = 0;
    explicit Failure(PixieResult code, std::string message, bool applied = false)
        : std::runtime_error(std::move(message)), result(code), possiblyApplied(applied) {}
};

[[noreturn]] void Reject(std::string message, PixieResult result = PIXIE_ERROR_ARGUMENT, int rpcCode = 0);
void Check(PixieResult result);
std::string String(const Json& params, const char* name);
double Number(const Json& p, const char* name);
int Integer(const Json& value, int minimum, int maximum);
bool Boolean(const Json& p, const char* name);
constexpr std::array<std::string_view, 8> kTriggerKinds{
    "key", "mouse_button", "mouse_move", "scroll", "text", "focus", "framebuffer_resize", "joystick_connection"
};
template<class Read> std::string Text(Read&& read) {
    // Metadata/name APIs do not measure. Avoid the one-MiB fallback on ordinary names.
    char small[256];
    const auto result = read(small, static_cast<int>(sizeof small));
    if (result != PIXIE_ERROR_BUFFER) {
        Check(result);
        return small;
    }
    std::vector<char> buffer(kMaxText);
    Check(read(buffer.data(), static_cast<int>(buffer.size())));
    return buffer.data();
}

class WorldCommands {
public:
    explicit WorldCommands(ProjectSession& session);
    Json ExecuteWorld(const std::string& method, const Json& p);
    Json Stats();
    Json StepResult(const Json& before);
    PixieSession* S() { return &view; }
    // This view never calls Stop or pixie_session_destroy. It owns no World/module.
    PixieSession view;
    std::thread::id owner = std::this_thread::get_id();
    bool mutationStarted = false;
    uint64_t generation = 0;
    std::string nonce;

private:
    uint64_t nextToken = 0;
    struct Snapshot {
        std::string text;
        std::vector<uint64_t> ids;
        std::set<uint32_t> handles;
        uint64_t revision = 0;
    };
    std::unordered_map<std::string, Snapshot> snapshots;
    struct Address { uint32_t entity; int type; int field; int list = -1; int index = -1; int metaType; };
    uint32_t Find(uint64_t id);
    uint32_t Entity(const Json& p);
    Json SceneId(uint32_t entity);
    int Type(const std::string& name);
    std::string TypeName(int type);
    std::string FieldName(int type, int field);
    int Field(int type, const std::string& name);
    PixieFieldInfo Info(int type, int field);
    Json Schema(int type);
    Json Triggers(const Json& p);
    Address Resolve(const Json& p);
    Json Decode(const PixieValue& value, int kind);
    PixieValue Encode(const Json& value, const PixieFieldInfo& info);
    Json Read(Address a);
    void Write(Address a, const Json& value);
    std::vector<uint32_t> Entities();
    Json Describe(uint32_t entity, bool components);
    std::string TakeSnapshot(const std::vector<uint32_t>& entities);
    bool ReferencesAny(Address a, const std::set<uint32_t>& targets);
    Json Restore(const std::string& token);
};
} // namespace pixie::dev

"""Check the shared player command surface against DevOps and the MCP catalog."""

from pathlib import Path
import re


ROOT = Path(__file__).resolve().parents[2]

# Only these host operations may bypass the shared in-memory commands.
HOST_OPERATIONS = {
    "transport": {"hello", "prepare_capture"},
    "input": {"key", "mouse_button", "cursor", "scroll", "trigger_post"},
    "frame advance": {"advance"},
    "project lifecycle": {"play", "stop", "reset"},
}

# Preserve quoted literals and ignore comments (including commented-out commands).
TOKEN = re.compile(r'''//[^\n]*|/\*.*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|\w+|==|!=|\S''', re.S)


def source(path):
    text = (ROOT / path).read_text(encoding="utf-8")
    return " ".join(token for token in TOKEN.findall(text) if not token.startswith(("//", "/*")))


def methods(text):
    return set(re.findall(r'"world\.([\w.-]+)"', text))


def catalog(text):
    array = re.search(r"\bWorldCommands = \[ ([^]]*)\]", text)
    if not array or not re.fullmatch(r'"\w+"(?: , "\w+")*(?: ,)? ', array[1]):
        raise SystemExit("Expected a literal ToolCatalog.WorldCommands array")
    names = re.findall(r'"(\w+)"', array[1])
    if len(names) != len(set(names)):
        raise SystemExit("Duplicate command in ToolCatalog.WorldCommands")
    return set(names)


def check(label, actual, expected):
    if actual != expected:
        raise SystemExit(f"{label}: unexpected {sorted(actual - expected)}, missing {sorted(expected - actual)}")


def main():
    shared = source("capi/src/WorldCommands.cpp")
    console = source("capi/src/ProjectDebug.cpp")
    dispatcher = source("devchannel/src/Dispatcher.cpp")
    player = source("devchannel/src/PlayerChannel.cpp")
    advertised = catalog(source("tools/pixie-mcp/ToolCatalog.cs"))

    # Require generic forwarding, so future operations work without adding aliases.
    prefix = re.search(r'(\w+) \. starts_with \( "world\." \)', console)
    if not prefix or not re.search(rf'\breturn \w+ \. ExecuteWorld \( {prefix[1]} , \w+ \)', console):
        raise SystemExit("Local console must forward the original world.* name to ExecuteWorld")
    check("Per-method overrides in the local console", methods(console), set())
    if "PIXIE_DEV_CHANNEL" in (shared + " " + console).split():
        raise SystemExit("Shared handlers and the local console must also work in Debug")
    if not re.search(r'\breturn ExecuteWorld \( \w+ , \w+ \)', dispatcher):
        raise SystemExit("Dispatcher must forward remaining methods to ExecuteWorld")

    host = set().union(*HOST_OPERATIONS.values())
    check("Unclassified DevOps bypass or missing host command", methods(dispatcher), host)
    common = methods(shared)
    check("Host commands exposed by the shared handlers", common & (host | {"capture"}), set())

    # PlayerChannel owns file capture, decorates hello and borrows stats for receipts.
    # prepare_capture is an internal render request, never an advertised MCP method.
    check("PlayerChannel routing", methods(player), {"capture", "hello", "stats"})
    check("ToolCatalog.WorldCommands", advertised, common | (host - {"prepare_capture"}) | {"capture"})
    print(f"PASS: {len(common)} shared commands, {len(host)} DevOps operations, {len(advertised)} MCP methods.")


if __name__ == "__main__":
    main()

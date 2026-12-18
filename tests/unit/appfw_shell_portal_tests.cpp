// SPDX-License-Identifier: MIT
//
// The portal `OpenURI` launcher (issue #1129) over the in-tree loopback bus. The server side is
// pre-fed bytes, so there is no daemon, socket, thread or clock beyond the launcher's own bounded
// deadline. A live `org.freedesktop.portal.Desktop` is not exercised here.

#include "portal_open_uri.hpp"
#include "shell_linux.hpp"
#include "tessera/dbus/transport.hpp"
#include "tessera/dbus/wire.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <vector>

namespace {

namespace appfw = tessera::appfw;
namespace dbus = tessera::dbus;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "appfw_shell_portal: " << message << "\n";
        ++g_failures;
    }
}

std::vector<std::uint8_t> bytes_of(std::string_view text) {
    return {text.begin(), text.end()};
}

// `sender` is what a real bus daemon would stamp on the reply: itself for daemon answers, and the
// portal's unique name for the portal's own. Issue #1485, so a forged reply can be scripted.
std::vector<std::uint8_t> reply(dbus::MessageType type, std::uint32_t reply_serial,
                                std::string_view sender = "org.freedesktop.DBus",
                                std::string_view body_signature = "",
                                const std::function<void(dbus::MessageWriter&)>& body = {}) {
    dbus::MessageHeader header;
    header.type = type;
    header.serial = 100 + reply_serial;
    header.reply_serial = reply_serial;
    header.sender = std::string(sender);
    header.signature = std::string(body_signature);
    if (type == dbus::MessageType::Error) {
        header.error_name = "org.freedesktop.DBus.Error.ServiceUnknown";
    }
    dbus::MessageWriter writer;
    (void)writer.begin_message(header);
    if (body) {
        body(writer);
    }
    (void)writer.end_message();
    return {writer.bytes().begin(), writer.bytes().end()};
}

void append(std::vector<std::uint8_t>& to, const std::vector<std::uint8_t>& from) {
    to.insert(to.end(), from.begin(), from.end());
}

std::vector<std::uint8_t> owner_reply(std::string_view unique_name) {
    return reply(dbus::MessageType::MethodReturn, 3, "org.freedesktop.DBus", "s",
                 [&](dbus::MessageWriter& w) { w.write_string(unique_name); });
}

// The full scripted exchange: Hello, GetNameOwner (the portal at :1.9), then OpenURI from the
// portal. `final_sender` is the sender of the third reply.
std::vector<std::uint8_t> scripted_exchange(dbus::MessageType final_type,
                                            std::string_view final_sender,
                                            std::string_view owner = ":1.9") {
    std::vector<std::uint8_t> server = bytes_of("OK 0123456789abcdef\r\n");
    append(server, reply(dbus::MessageType::MethodReturn, 1));
    append(server, owner_reply(owner));
    append(server, reply(final_type, 2, final_sender));
    return server;
}

bool contains(const std::vector<std::uint8_t>& haystack, const std::vector<std::uint8_t>& needle) {
    return std::search(haystack.begin(), haystack.end(), needle.begin(), needle.end()) !=
           haystack.end();
}

struct Run {
    bool ok = false;
    std::vector<std::uint8_t> written;
};

Run run_portal(const std::vector<std::uint8_t>& server_bytes, const std::string& url,
               int timeout_ms = 2000) {
    auto pair = dbus::LoopbackTransport::create();
    pair.first->feed(server_bytes);
    Run result;
    result.ok = appfw::portal_open_uri(*pair.first, dbus::BusAddress{}, url, timeout_ms);
    result.written = pair.first->take_written();
    return result;
}

void test_call_bytes() {
    const auto call = appfw::build_portal_open_uri_call(2, "https://a.test/");
    expect(!call.empty(), "call frames");
    expect(contains(call, bytes_of("org.freedesktop.portal.OpenURI")), "interface present");
    expect(contains(call, bytes_of("OpenURI")), "member present");
    expect(contains(call, bytes_of("https://a.test/")), "uri is the one string argument");
    expect(contains(call, bytes_of("ssa{sv}")), "signature is ssa{sv}");
    // Hostile input is data in a string argument, never a separate header or argument.
    const auto odd = appfw::build_portal_open_uri_call(2, "https://a.test/\" ; rm -rf");
    expect(!odd.empty(), "shell metacharacters are plain data");
    const std::string huge(dbus::kMaxWireBody + 16, 'a');
    expect(appfw::build_portal_open_uri_call(2, "https://x/" + huge).empty(),
           "over-long URL refuses to frame");
}

void test_exchange() {
    std::vector<std::uint8_t> server = scripted_exchange(dbus::MessageType::MethodReturn, ":1.9");
    const Run good = run_portal(server, "https://a.test/");
    expect(good.ok, "method return from the portal owner is success");
    expect(contains(good.written, bytes_of("BEGIN\r\n")), "SASL completes before binary traffic");
    expect(contains(good.written, bytes_of("GetNameOwner")),
           "the portal owner is resolved before the call");
    expect(contains(good.written, bytes_of("org.freedesktop.portal.Desktop")),
           "GetNameOwner asks for the portal's well-known name");
    expect(contains(good.written, appfw::build_portal_open_uri_call(2, "https://a.test/")),
           "the exact OpenURI call is sent");
    expect(contains(good.written, bytes_of("Hello")), "Hello is sent");
    // A second AUTH line makes a real dbus-daemon answer `ERROR` after BEGIN, which the binary
    // parser cannot read (found by appfw_shell_portal_live, issue #1160).
    const std::string wire(good.written.begin(), good.written.end());
    std::size_t auth_lines = 0;
    for (std::size_t at = wire.find("AUTH EXTERNAL"); at != std::string::npos;
         at = wire.find("AUTH EXTERNAL", at + 1)) {
        ++auth_lines;
    }
    expect(auth_lines == 1, "the AUTH line is written exactly once");

    // Issue #1485 (a): a `MethodReturn` with the right serial but a different sender is not the
    // portal's answer and must not count. The launcher falls through to its deadline and refuses.
    const Run forged = run_portal(scripted_exchange(dbus::MessageType::MethodReturn, ":1.66"),
                                  "https://a.test/", 120);
    expect(!forged.ok, "a reply from an unexpected sender is ignored");
    // A deny-answer the portal never sent is equally refused.
    const Run forged_error =
        run_portal(scripted_exchange(dbus::MessageType::Error, ":1.66"), "https://a.test/", 120);
    expect(!forged_error.ok, "a forged error reply is ignored");

    // A forged `GetNameOwner` answer must not nominate the attacker as the portal owner.
    std::vector<std::uint8_t> forged_owner = bytes_of("OK 0123456789abcdef\r\n");
    append(forged_owner, reply(dbus::MessageType::MethodReturn, 1));
    append(forged_owner, reply(dbus::MessageType::MethodReturn, 3, ":1.66", "s",
                               [](dbus::MessageWriter& w) { w.write_string(":1.66"); }));
    append(forged_owner, reply(dbus::MessageType::MethodReturn, 2, ":1.66"));
    expect(!run_portal(forged_owner, "https://a.test/", 120).ok,
           "a forged owner answer is dropped and the call times out");

    std::vector<std::uint8_t> refused = bytes_of("OK 0123456789abcdef\r\n");
    append(refused, reply(dbus::MessageType::MethodReturn, 1));
    append(refused, owner_reply(":1.9"));
    append(refused, reply(dbus::MessageType::Error, 2, ":1.9"));
    expect(!run_portal(refused, "https://a.test/").ok, "a portal error is failure");

    // The portal has no owner: the daemon answers GetNameOwner with an error. Refused, promptly.
    std::vector<std::uint8_t> no_portal = bytes_of("OK 0123456789abcdef\r\n");
    append(no_portal, reply(dbus::MessageType::MethodReturn, 1));
    append(no_portal, reply(dbus::MessageType::Error, 3));
    expect(!run_portal(no_portal, "https://a.test/").ok, "no portal owner is a refusal");

    std::vector<std::uint8_t> no_hello = bytes_of("OK 0123456789abcdef\r\n");
    append(no_hello, reply(dbus::MessageType::Error, 1));
    expect(!run_portal(no_hello, "https://a.test/").ok, "a failed Hello is failure");

    // A forged Hello (from another connection) fails the handshake.
    std::vector<std::uint8_t> forged_hello = bytes_of("OK 0123456789abcdef\r\n");
    append(forged_hello, reply(dbus::MessageType::MethodReturn, 1, ":1.66"));
    expect(!run_portal(forged_hello, "https://a.test/").ok, "a forged Hello is refused");

    std::vector<std::uint8_t> skipped = bytes_of("OK 0123456789abcdef\r\n");
    append(skipped, reply(dbus::MessageType::MethodReturn, 2, ":1.9"));
    expect(!run_portal(skipped, "https://a.test/").ok, "an answer without Hello is not trusted");

    expect(!run_portal(bytes_of("REJECTED EXTERNAL\r\n"), "https://a.test/").ok, "auth rejected");
    expect(!run_portal({}, "https://a.test/", 60).ok, "a silent bus hits the deadline");
    expect(!run_portal(bytes_of("OK 0123\r\n"), "https://a.test/", 60).ok,
           "auth without a reply hits the deadline");

    auto pair = dbus::LoopbackTransport::create();
    pair.second->close();
    expect(!appfw::portal_open_uri(*pair.first, dbus::BusAddress{}, "https://a.test/", 500),
           "a closed peer is failure, not a hang");
}

// Saves and restores one environment variable across a test that must alter what
// `linux_default_open_url` sees. The portal test binary is single-threaded.
class ScopedEnvironment {
public:
    explicit ScopedEnvironment(const char* name)
        : name_(name) {
        const char* current = std::getenv(name);
        if (current != nullptr) {
            had_value_ = true;
            saved_ = current;
        }
    }
    ~ScopedEnvironment() {
        if (had_value_) {
            ::setenv(name_, saved_.c_str(), 1);
        } else {
            ::unsetenv(name_);
        }
    }
    ScopedEnvironment(const ScopedEnvironment&) = delete;
    ScopedEnvironment& operator=(const ScopedEnvironment&) = delete;

    void set(const std::string& value) const {
        ::setenv(name_, value.c_str(), 1);
    }
    void clear() const {
        ::unsetenv(name_);
    }

private:
    const char* name_;
    bool had_value_ = false;
    std::string saved_;
};

void test_path_lookup() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "tessera_portal_path_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "bin");
    {
        std::ofstream(dir / "bin" / "xdg-open") << "#!/bin/sh\n";
    }
    ::chmod((dir / "bin" / "xdg-open").c_str(), 0755);
    {
        std::ofstream(dir / "bin" / "not-exec") << "x";
    }
    ::chmod((dir / "bin" / "not-exec").c_str(), 0644);
    const std::string path = "/nonexistent:" + (dir / "bin").string();
    expect(appfw::find_program_in_path("xdg-open", path) == (dir / "bin" / "xdg-open").string(),
           "found on a later PATH entry");
    expect(appfw::find_program_in_path("not-exec", path).empty(), "non-executable is skipped");
    expect(appfw::find_program_in_path("missing", path).empty(), "missing program");
    expect(appfw::find_program_in_path("xdg-open", "").empty(), "empty PATH");
    expect(appfw::find_program_in_path("xdg-open", ":" + path.substr(13)).size() > 0,
           "empty entry skipped, rest honoured");
    expect(appfw::find_program_in_path("../bin/xdg-open", path).empty(), "no path components");
    fs::remove_all(dir);
}

// The default launcher picks `xdg-open` when it is on the PATH and falls through to the portal's
// OpenURI otherwise (#1129). Cleared session variables make the fallback refusal deterministic.
void test_default_launcher_selection() {
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / "tessera_portal_default_test";
    fs::remove_all(dir);
    fs::create_directories(dir / "bin");
    {
        std::ofstream(dir / "bin" / "xdg-open") << "#!/bin/sh\nexit 0\n";
    }
    ::chmod((dir / "bin" / "xdg-open").c_str(), 0755);
    const std::string bin = (dir / "bin").string();

    ScopedEnvironment path_env("PATH");
    ScopedEnvironment dbus_env("DBUS_SESSION_BUS_ADDRESS");
    ScopedEnvironment runtime_env("XDG_RUNTIME_DIR");
    path_env.set(bin);
    expect(appfw::linux_default_open_url("https://a.test/", bin.c_str(), 2000),
           "xdg-open on PATH is the selected launcher");

    dbus_env.clear();
    runtime_env.clear();
    path_env.set("");
    expect(!appfw::linux_default_open_url("https://a.test/", "", 100),
           "without xdg-open the portal fallback refuses when there is no session bus");
    fs::remove_all(dir);
}

} // namespace

int main() {
    test_call_bytes();
    test_exchange();
    test_path_lookup();
    test_default_launcher_selection();
    if (g_failures != 0) {
        std::cerr << "appfw_shell_portal: " << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "appfw_shell_portal: ok\n";
    return 0;
}

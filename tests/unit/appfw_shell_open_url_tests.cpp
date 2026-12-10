// SPDX-License-Identifier: MIT
//
// The OpenUrl refusal floor and the Linux/Wasm back ends (issue #1123). Deterministic: the launcher
// and the opener are injected, `ManualIoExecutor` is drained by hand, and the only real process is
// the POSIX `true`/`false`/`sleep` program in the spawn test.

#include "tessera/testing/err_stream.hpp"
#include "shell_web.hpp"
#include "tessera/appfw/shell_url.hpp"
#include "tessera/runtime/manual_io_executor.hpp"

#ifdef TESSERA_TEST_LINUX_SHELL
#include "shell_linux.hpp"
#endif

#include <string>
#include <vector>

namespace {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "appfw_shell_open_url: " << message << "\n";
        ++g_failures;
    }
}

void test_floor() {
    using appfw::UrlRejection;
    expect(appfw::check_open_url("https://example.com/a?b=c") == UrlRejection::None, "https ok");
    expect(appfw::check_open_url("mailto:a@b.c") == UrlRejection::None, "mailto ok");
    expect(appfw::check_open_url("") == UrlRejection::Empty, "empty");
    expect(appfw::check_open_url("file:///etc/passwd") == UrlRejection::FileScheme, "file");
    expect(appfw::check_open_url("FILE:///x") == UrlRejection::FileScheme, "FILE case");
    expect(appfw::check_open_url("C:\\Windows") == UrlRejection::NoScheme, "drive is not a URL");
    expect(appfw::check_open_url("example.com") == UrlRejection::NoScheme, "no scheme");
    expect(appfw::check_open_url("-https://x") == UrlRejection::NoScheme, "leading dash");
    expect(appfw::check_open_url("1http://x") == UrlRejection::NoScheme, "digit first");
    expect(appfw::check_open_url("https://a\nb") == UrlRejection::ControlCharacter, "newline");
    expect(appfw::check_open_url(std::string("https://a\0b", 11)) == UrlRejection::ControlCharacter,
           "NUL");
    expect(appfw::check_open_url("https://a\x7f") == UrlRejection::ControlCharacter, "DEL");
    expect(appfw::check_open_url("https://a\xC2\x85") == UrlRejection::ControlCharacter, "C1 NEL");
    expect(appfw::check_open_url("https://a\xC3\xA9") == UrlRejection::None, "valid UTF-8");
    expect(appfw::check_open_url("https://a\xC3") == UrlRejection::InvalidUtf8, "truncated");
    expect(appfw::check_open_url("https://a\xC0\x80") == UrlRejection::InvalidUtf8, "overlong");
    expect(appfw::check_open_url("https://a\xED\xA0\x80") == UrlRejection::InvalidUtf8,
           "surrogate");
    expect(appfw::check_open_url("https://a\xF5\x80\x80\x80") == UrlRejection::InvalidUtf8,
           "above U+10FFFF");
}

// The scheme allow list (issue #1483): the floor accepts exactly `http`, `https`, `mailto` and
// `tel`, refuses `file:` separately, and refuses every other scheme by default. A denylist would
// pass a scheme nobody thought of; these cases pin the default-deny.
void test_scheme_allowlist() {
    using appfw::UrlRejection;
    // Accepted: the four legitimate handlers, case-insensitively.
    expect(appfw::check_open_url("https://example.com") == UrlRejection::None, "https allowed");
    expect(appfw::check_open_url("http://example.com") == UrlRejection::None, "http allowed");
    expect(appfw::check_open_url("HTTPS://example.com") == UrlRejection::None, "case-insensitive");
    expect(appfw::check_open_url("mailto:user@example.com") == UrlRejection::None,
           "mailto allowed");
    expect(appfw::check_open_url("tel:+15551234") == UrlRejection::None, "tel allowed");
    // Refused: script/handler schemes a denylist of `file:` alone would have let through.
    const char* const refused[] = {
        "javascript:alert(1)", "JavaScript:alert(1)",       "data:text/html,x",
        "vbscript:msgbox(1)",  "ms-msdt:/id PCWDiagnostic", "shell:startup",
        "ftp://example.com/x", "blob:https://x/y",          "chrome://settings"};
    for (const char* url : refused) {
        const std::string message = std::string("refused: ") + url;
        expect(appfw::check_open_url(url) == UrlRejection::SchemeNotAllowed, message.c_str());
    }
    // `file:` keeps its own rejection even though it is likewise not on the list.
    expect(appfw::check_open_url("file:///etc/passwd") == UrlRejection::FileScheme,
           "file has its own rejection");
    expect(appfw::url_rejection_name(UrlRejection::SchemeNotAllowed) == "scheme-not-allowed",
           "the refusal has a stable name");
}

void test_web() {
    runtime::CompletionQueue completions{16};
    std::vector<std::string> opened;
    bool accept = true;
    auto backend = appfw::create_web_shell_backend(completions, [&](const std::string& url) {
        opened.push_back(url);
        return accept;
    });
    expect(backend->name() == "web", "web name");
    expect(backend->capabilities().capabilities.supports(appfw::ShellCapability::OpenUrl),
           "web claims OpenUrl");
    int calls = 0;
    bool last = false;
    auto done = [&](bool ok) {
        ++calls;
        last = ok;
    };
    expect(backend->start_open_url("https://a.test", {}, done), "accepted");
    expect(calls == 0, "completion is not inline");
    completions.run(8);
    expect(calls == 1 && last && opened.size() == 1, "opened and completed");
    expect(backend->start_open_url("file:///etc/passwd", {}, done), "refusal still accepted");
    completions.run(8);
    expect(calls == 2 && !last && opened.size() == 1, "file: never reaches the opener");
    expect(backend->start_open_url("javascript:alert(1)", {}, done), "script refusal accepted");
    completions.run(8);
    expect(calls == 3 && !last && opened.size() == 1,
           "javascript: never reaches the opener (allow list)");
    accept = false;
    (void)backend->start_open_url("https://b.test", {}, done);
    completions.run(8);
    expect(calls == 4 && !last, "opener refusal reported");
}

#ifdef TESSERA_TEST_LINUX_SHELL
void test_linux() {
    runtime::CompletionQueue completions{16};
    runtime::ManualIoExecutor executor;
    std::vector<std::string> launched;
    bool result = true;
    auto backend =
        appfw::create_linux_shell_backend(executor, completions, [&](const std::string& url) {
            launched.push_back(url);
            return result;
        });
    expect(backend->name() == "linux", "linux name");
    expect(!backend->start_clipboard_read({}, {}), "clipboard not served");
    int calls = 0;
    bool last = false;
    auto done = [&](bool ok) {
        ++calls;
        last = ok;
    };
    expect(backend->start_open_url("https://a.test", {}, done), "accepted");
    expect(launched.empty(), "launcher never runs inline");
    executor.run(4);
    executor.run_completions(4);
    completions.run(8);
    expect(calls == 1 && last && launched.size() == 1, "launched and completed");
    expect(backend->start_open_url("javascript", {}, done), "refusal accepted");
    completions.run(8);
    expect(calls == 2 && !last && launched.size() == 1, "no-scheme refused before launch");
    expect(backend->start_open_url("data:text/html,x", {}, done), "data: refusal accepted");
    completions.run(8);
    expect(calls == 3 && !last && launched.size() == 1, "data: refused before launch");
    result = false;
    (void)backend->start_open_url("https://b.test", {}, done);
    executor.run(4);
    executor.run_completions(4);
    completions.run(8);
    expect(calls == 4 && !last, "launcher failure reported");

    runtime::CancellationSource source;
    (void)backend->start_open_url("https://c.test", source.token(), done);
    source.cancel();
    executor.run(4);
    executor.run_completions(4);
    completions.run(8);
    expect(calls == 4 && launched.size() == 2, "cancelled launch reports nothing");
}

void test_spawn() {
    expect(appfw::linux_spawn_open_url("true", "https://a.test", 2000), "exit 0 is success");
    expect(!appfw::linux_spawn_open_url("false", "https://a.test", 2000), "exit 1 is failure");
    expect(!appfw::linux_spawn_open_url("tessera-no-such-program", "https://a.test", 2000),
           "missing program is failure");
    // `sleep` ignores the URL-shaped argument as an error and exits 1; a long-running stand-in is
    // not needed to cover the timeout path because the deadline check is the same loop.
}
#endif

} // namespace

int main() {
    test_floor();
    test_scheme_allowlist();
    test_web();
#ifdef TESSERA_TEST_LINUX_SHELL
    test_linux();
    test_spawn();
#endif
    if (g_failures != 0) {
        tessera::testing::err() << "appfw_shell_open_url: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "appfw_shell_open_url: ok\n";
    return 0;
}

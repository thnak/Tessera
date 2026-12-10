// SPDX-License-Identifier: MIT
//
// The Android shell back end's OpenUrl over an injected launcher (issue #1129). Deterministic and
// host-only: no NDK, no JNI and no device. The JNI launcher and the `ACTION_VIEW` intent itself are
// not exercised here; they need an emulator (see docs/specs/platform-shell-v1.md section 1).

#include "tessera/testing/err_stream.hpp"
#include "shell_android.hpp"
#include "tessera/runtime/manual_io_executor.hpp"

#include <string>
#include <vector>

namespace {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;

int g_failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "appfw_shell_android: " << message << "\n";
        ++g_failures;
    }
}

void drain(runtime::ManualIoExecutor& executor, runtime::CompletionQueue& completions) {
    executor.run(4);
    executor.run_completions(4);
    completions.run(8);
}

} // namespace

int main() {
    runtime::CompletionQueue completions{16};
    runtime::ManualIoExecutor executor;
    std::vector<std::string> launched;
    bool result = true;
    auto backend =
        appfw::create_android_shell_backend(executor, completions, [&](const std::string& url) {
            launched.push_back(url);
            return result;
        });
    expect(backend->name() == "android", "android name");
    expect(backend->capabilities().capabilities.supports(appfw::ShellCapability::OpenUrl),
           "claims OpenUrl");
    expect(!backend->capabilities().capabilities.supports(appfw::ShellCapability::ClipboardText),
           "does not claim clipboard");
    expect(!backend->start_clipboard_read({}, {}), "clipboard not served");

    int calls = 0;
    bool last = false;
    auto done = [&](bool ok) {
        ++calls;
        last = ok;
    };
    expect(backend->start_open_url("https://a.test/x?y=1", {}, done), "accepted");
    expect(launched.empty() && calls == 0, "launcher and completion never run inline");
    drain(executor, completions);
    expect(calls == 1 && last && launched.size() == 1, "launched and completed");
    expect(launched[0] == "https://a.test/x?y=1", "the URL reaches the launcher unchanged");

    for (const char* bad : {"file:///sdcard/x", "javascript", "", "https://a\nb", "-x://y"}) {
        expect(backend->start_open_url(bad, {}, done), "refusal is still accepted");
        completions.run(8);
        expect(!last, "refused URL reports false");
    }
    expect(launched.size() == 1, "refused URLs never reach the launcher");
    expect(calls == 6, "every refusal completes exactly once");

    result = false;
    (void)backend->start_open_url("https://b.test", {}, done);
    drain(executor, completions);
    expect(calls == 7 && !last, "no handler is reported as false");

    runtime::CancellationSource source;
    (void)backend->start_open_url("https://c.test", source.token(), done);
    source.cancel();
    drain(executor, completions);
    expect(calls == 7 && launched.size() == 2, "cancelled launch reports nothing");

    runtime::CancellationSource early;
    early.cancel();
    expect(backend->start_open_url("https://d.test", early.token(), done),
           "pre-cancelled accepted");
    drain(executor, completions);
    expect(calls == 7 && launched.size() == 2, "pre-cancelled never launches");

    // A host build with no JNI launcher must not claim a capability nothing serves.
    auto bare = appfw::create_android_shell_backend(executor, completions, {});
    expect(!bare->capabilities().capabilities.supports(appfw::ShellCapability::OpenUrl),
           "no launcher, no OpenUrl");
    expect(!bare->start_open_url("https://a.test", {}, done), "no launcher refuses at start");

    if (g_failures != 0) {
        tessera::testing::err() << "appfw_shell_android: " << g_failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "appfw_shell_android: ok\n";
    return 0;
}

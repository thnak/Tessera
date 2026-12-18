// SPDX-License-Identifier: MIT
//
// The Win32 shell back end's external-URL path (issue #1040). The launcher is injected, so no test
// starts a browser; the back end is driven by a `ManualIoExecutor` and a hand-drained
// `CompletionQueue`, so nothing here sleeps, starts a thread or reads a wall clock.

#ifdef _WIN32

#include "shell_win32.hpp"
#include "tessera/appfw/shell.hpp"
#include "tessera/appfw/shell_types.hpp"
#include "tessera/hal/manual_platform.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/manual_io_executor.hpp"

#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace appfw = tessera::appfw;
namespace runtime = tessera::runtime;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "appfw_shell_win32: " << message << "\n";
        ++g_failures;
    }
}

std::vector<std::wstring> g_launched;
bool g_launch_result = true;

bool fake_launcher(const std::wstring& url) {
    g_launched.push_back(url);
    return g_launch_result;
}

void test_url_filter() {
    expect(appfw::win32_open_url_wide("https://example.com/a?b=c").has_value(),
           "https is accepted");
    expect(appfw::win32_open_url_wide("mailto:a@b.example").has_value(), "mailto is accepted");
    const auto wide = appfw::win32_open_url_wide("https://example.com/\xC3\xA9");
    expect(wide.has_value() && wide->back() == 0x00E9, "UTF-8 converts to UTF-16");
    expect(!appfw::win32_open_url_wide("C:\\Windows\\notepad.exe").has_value(),
           "a drive path is not a scheme");
    expect(!appfw::win32_open_url_wide("notepad.exe").has_value(), "a bare name is refused");
    expect(!appfw::win32_open_url_wide("\\\\host\\share\\x.exe").has_value(),
           "a UNC path is refused");
    expect(!appfw::win32_open_url_wide("file:///C:/x.exe").has_value(), "file: is refused");
    expect(!appfw::win32_open_url_wide("FILE:///C:/x.exe").has_value(), "FILE: is refused");
    // The allow list mirrors `check_open_url` (issue #1483): a script/handler scheme is refused.
    for (const char* url : {"javascript:alert(1)", "data:text/html,x", "ms-msdt:/id x",
                            "shell:startup", "vbscript:x", "ftp://example.com"}) {
        expect(!appfw::win32_open_url_wide(url).has_value(),
               std::string("scheme not on the allow list refused: ") + url);
    }
    expect(appfw::win32_open_url_wide("tel:+15551234").has_value(), "tel is accepted");
    expect(!appfw::win32_open_url_wide("https://a\nb").has_value(),
           "a control character is refused");
    expect(!appfw::win32_open_url_wide("https://a\xFF").has_value(), "invalid UTF-8 is refused");
    expect(!appfw::win32_open_url_wide("https://a\xC2\x85").has_value(), "a C1 control is refused");
    expect(!appfw::win32_open_url_wide("https:").has_value(), "an empty remainder is refused");
    expect(!appfw::win32_open_url_wide("").has_value(), "empty is refused");
}

struct Rig {
    tessera::hal::ManualPlatform platform{tessera::hal::PlatformDesc{}};
    runtime::ManualIoExecutor executor{4};
    runtime::CompletionQueue completions{16};
    std::unique_ptr<appfw::ShellBackend> backend =
        appfw::create_win32_shell_backend(platform, executor, completions, &fake_launcher);

    // body, then the executor's completion, then the queue the UI thread drains
    void pump() {
        executor.run(8);
        executor.run_completions(8);
        completions.run(8);
    }
};

void test_open_url() {
    g_launched.clear();
    g_launch_result = true;
    Rig rig;
    expect((rig.backend->capabilities().capabilities.supported &
            appfw::shell_capability_bit(appfw::ShellCapability::OpenUrl)) != 0,
           "the Win32 set claims OpenUrl");
    int calls = 0;
    bool ok = false;
    expect(rig.backend->start_open_url("https://example.com", {},
                                       [&](bool result) {
                                           ++calls;
                                           ok = result;
                                       }),
           "accepted");
    expect(g_launched.empty() && calls == 0, "nothing ran on the submitting stack");
    rig.pump();
    expect(calls == 1 && ok, "one successful completion");
    expect(g_launched.size() == 1 && g_launched[0] == L"https://example.com",
           "the shell got the URL");
}

void test_failure_and_refusal() {
    g_launched.clear();
    g_launch_result = false;
    Rig rig;
    int calls = 0;
    bool ok = true;
    auto done = [&](bool result) {
        ++calls;
        ok = result;
    };
    (void)rig.backend->start_open_url("https://example.com", {}, done);
    rig.pump();
    expect(calls == 1 && !ok, "a shell failure completes as false");

    g_launch_result = true;
    g_launched.clear();
    calls = 0;
    ok = true;
    (void)rig.backend->start_open_url("C:\\Windows\\notepad.exe", {}, done);
    rig.pump();
    expect(calls == 1 && !ok, "a refused URL completes as false");
    expect(g_launched.empty(), "a refused URL never reaches the launcher");
}

void test_cancel_and_full_executor() {
    g_launched.clear();
    g_launch_result = true;
    Rig rig;
    runtime::CancellationSource source;
    int calls = 0;
    (void)rig.backend->start_open_url("https://example.com", source.token(),
                                      [&](bool) { ++calls; });
    source.cancel();
    rig.pump();
    expect(calls == 0 && g_launched.empty(), "a cancelled open does nothing");

    runtime::ManualIoExecutor tiny{1};
    auto backend =
        appfw::create_win32_shell_backend(rig.platform, tiny, rig.completions, &fake_launcher);
    expect(backend->start_open_url("https://a.example", {}, [](bool) {}), "first fits");
    expect(!backend->start_open_url("https://b.example", {}, [](bool) {}),
           "a full executor refuses, so the module reports it");
}

void test_clipboard_comes_from_platform() {
    Rig rig;
    expect(rig.platform.clipboard().write_text("from platform").has_value(),
           "the platform clipboard accepts a write");
    int calls = 0;
    std::optional<appfw::ClipboardContent> got;
    expect(rig.backend->start_clipboard_read({},
                                             [&](std::optional<appfw::ClipboardContent> value) {
                                                 ++calls;
                                                 got = std::move(value);
                                             }),
           "the clipboard read is accepted");
    rig.pump();
    expect(calls == 1 && got.has_value() && got->text == "from platform",
           "the shell backend reads the platform's clipboard");
}

} // namespace

int main() {
    test_url_filter();
    test_open_url();
    test_failure_and_refusal();
    test_cancel_and_full_executor();
    test_clipboard_comes_from_platform();
    if (g_failures != 0) {
        std::cerr << "appfw_shell_win32: " << g_failures << " failure(s)\n";
        return 1;
    }
    std::cout << "appfw_shell_win32: ok\n";
    return 0;
}

#else

int main() {
    return 0;
}

#endif

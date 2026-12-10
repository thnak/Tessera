// SPDX-License-Identifier: MIT
//
// `clipboard_read` (ADR-110, issue #1527): a read on the rising edge of `active`, through the
// `hal::Clipboard` seam, with failures as values.

#include "tessera/hal/clipboard.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/behavior/clipboard_read.hpp"

#include <array>
#include <string>

namespace {

using tessera::hal::MemoryClipboard;
using tessera::hal::UnsupportedClipboard;
using tessera::ui::behavior::ArgsView;
using tessera::ui::behavior::ArgValue;
using tessera::ui::behavior::ClipboardRead;
using tessera::ui::behavior::make_arg;
using tessera::ui::behavior::Services;
using tessera::ui::behavior::Targets;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "clipboard_read: " << message << "\n";
        ++failures;
    }
}

void set_active(ClipboardRead& behavior, bool active) {
    const std::array<ArgValue, 1> values{make_arg(active)};
    behavior.update(ArgsView{values});
}

void attach(ClipboardRead& behavior, tessera::hal::Clipboard* clipboard, bool active) {
    const std::array<ArgValue, 1> values{make_arg(active)};
    behavior.attach(Targets{}, Services{.clipboard = clipboard}, ArgsView{values});
}

void test_reads_on_the_rising_edge() {
    MemoryClipboard clipboard;
    expect(clipboard.write_text("pasted \xE2\x9C\x93").has_value(),
           "the clipboard accepts the text");
    ClipboardRead behavior;
    attach(behavior, &clipboard, false);
    expect(behavior.outputs()[0].text.empty() && !behavior.outputs()[1].boolean,
           "nothing is read while inactive");
    set_active(behavior, true);
    expect(behavior.outputs()[0].text == "pasted \xE2\x9C\x93", "the text arrives on the edge");
    expect(behavior.outputs()[1].boolean && !behavior.outputs()[2].boolean, "read, not failed");
    expect(clipboard.write_text("changed").has_value(), "the clipboard accepts the text");
    set_active(behavior, true);
    expect(behavior.outputs()[0].text == "pasted \xE2\x9C\x93",
           "staying active does not read again");
    set_active(behavior, false);
    expect(!behavior.outputs()[1].boolean && behavior.outputs()[0].text == "pasted \xE2\x9C\x93",
           "inactive clears read and keeps the text");
    set_active(behavior, true);
    expect(behavior.outputs()[0].text == "changed", "the next edge reads again");
}

void test_attach_active_reads_at_once() {
    MemoryClipboard clipboard;
    expect(clipboard.write_text("now").has_value(), "the clipboard accepts the text");
    ClipboardRead behavior;
    attach(behavior, &clipboard, true);
    expect(behavior.outputs()[0].text == "now" && behavior.outputs()[1].boolean,
           "attaching active reads");
}

void test_failures_are_values() {
    ClipboardRead none;
    attach(none, nullptr, true);
    expect(none.outputs()[2].boolean && !none.outputs()[1].boolean, "no seam: failed");
    UnsupportedClipboard unsupported;
    ClipboardRead behavior;
    attach(behavior, &unsupported, true);
    expect(behavior.outputs()[2].boolean && behavior.outputs()[0].text.empty(),
           "an unsupported backend: failed, no text");
    behavior.detach();
    expect(!behavior.outputs()[2].boolean, "detach restores the defaults");
}

} // namespace

int main() {
    test_reads_on_the_rising_edge();
    test_attach_active_reads_at_once();
    test_failures_are_values();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "clipboard_read tests passed\n";
    return 0;
}

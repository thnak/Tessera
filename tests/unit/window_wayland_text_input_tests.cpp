// SPDX-License-Identifier: MIT
//
// Wayland IME (issue #1088): zwp_text_input_v3 events from a fake compositor reach the
// application's ui::InputQueue as the normalized composition contract (CompositionStart/Update/End
// with a byte caret, committed text as EditText before the CompositionEnd), and the client's
// enable/disable/cursor-rectangle requests reach the compositor with the protocol's commit rules.
//
// Headless and deterministic: the fake compositor (harness/fake_wayland_compositor.hpp) runs
// in-process on a private socket and sends exactly the events a test commands. Real input-method
// behaviour (IBus, fcitx5) is a manual check.

#include "harness/fake_wayland_compositor.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/input.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

namespace {

using fake_wayland::FakeCompositor;
using tessera::hal::WindowEvent;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;

// text-input-unstable-v3 enum values; the protocol fixes them.
constexpr std::uint32_t ZWP_TEXT_INPUT_V3_CHANGE_CAUSE_INPUT_METHOD = 0;
constexpr std::uint32_t ZWP_TEXT_INPUT_V3_CHANGE_CAUSE_OTHER = 1;
constexpr std::uint32_t ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE = 0;
constexpr std::uint32_t ZWP_TEXT_INPUT_V3_CONTENT_HINT_HIDDEN_TEXT = 0x40;
constexpr std::uint32_t ZWP_TEXT_INPUT_V3_CONTENT_HINT_SENSITIVE_DATA = 0x80;
constexpr std::uint32_t ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_EMAIL = 6;
constexpr std::uint32_t ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD = 8;

int failures = 0;

void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "window_wayland_text_input: " << message << "\n";
        ++failures;
    }
}

std::string text_of(const InputEvent& event) {
    return std::string(event.text.data(), event.text_size);
}

struct Fixture {
    explicit Fixture(const char* label)
        : socket("tessera-ti-" + std::to_string(getpid()) + "-" + label),
          compositor(std::vector<std::uint32_t>{0}, -1, socket.c_str()),
          queue(64) {
        if (!compositor.ok()) {
            expect(false, std::string(label) + ": fake compositor socket");
            return;
        }
        setenv("WAYLAND_DISPLAY", socket.c_str(), 1);
        platform = tessera::hal::create_platform(tessera::hal::PlatformDesc{});
        tessera::hal::WindowDesc desc;
        desc.title = std::string("Tessera Wayland text input ") + label;
        desc.width = 320;
        desc.height = 200;
        desc.visible = false;
        window = platform != nullptr ? platform->create_window(desc) : nullptr;
        if (window == nullptr) {
            expect(false, std::string(label) + ": create_window");
            return;
        }
        window->set_input_queue(&queue);
        // The text input exists once the manager and the seat are both bound.
        expect(pump_until([&] { return compositor.text_input().ready(); }),
               std::string(label) + ": text input created");
    }

    template<typename Done> bool pump_until(Done done, int attempts = 300) {
        std::array<WindowEvent, 16> events{};
        for (int attempt = 0; attempt < attempts; ++attempt) {
            (void)platform->pump(0.01);
            (void)window->poll_events(events);
            if (done()) {
                return true;
            }
        }
        return false;
    }

    // Waits for `count` queued events and pops them all.
    std::vector<InputEvent> collect(std::size_t count, int attempts = 300) {
        std::vector<InputEvent> out;
        (void)pump_until(
            [&] {
                InputEvent event;
                while (queue.pop(event)) {
                    out.push_back(event);
                }
                return out.size() >= count;
            },
            attempts);
        return out;
    }

    // Pumps a while and reports whether any event arrived (a negative check, bounded).
    bool quiet() {
        return collect(1, 25).empty();
    }

    bool wait_commits(int commits) {
        return pump_until([&] { return compositor.text_input().observed().commits >= commits; });
    }

    std::string socket;
    FakeCompositor compositor;
    std::unique_ptr<tessera::hal::Platform> platform;
    tessera::ui::InputQueue queue;
    std::unique_ptr<tessera::hal::Window> window;
};

void check_enable_and_rect() {
    Fixture f("enable");
    if (f.window == nullptr) {
        return;
    }
    // A rect before the focus arrives is remembered, not sent.
    f.window->set_text_input_rect({10.5F, 20.25F, 2.0F, 18.0F});
    f.compositor.text_input().enter();
    expect(f.wait_commits(1), "enter produces a commit");
    auto seen = f.compositor.text_input().observed();
    expect(seen.enabled, "the input is enabled on enter");
    expect(seen.purpose == 0 && seen.hint == 0, "content type is normal text, no hint");
    expect(seen.x == 10 && seen.y == 20 && seen.width == 3 && seen.height == 19,
           "the remembered rect is replayed on enable (floor origin, ceil far edge)");
    expect(seen.surrounding_requests == 0, "no surrounding text is sent until published");

    f.window->set_text_input_rect({100.0F, 50.0F, 1.0F, 20.0F});
    expect(f.wait_commits(2), "a moved caret commits");
    seen = f.compositor.text_input().observed();
    expect(seen.x == 100 && seen.y == 50 && seen.width == 1 && seen.height == 20, "new rect");
    f.window->set_text_input_rect({100.0F, 50.0F, 1.0F, 20.0F});
    expect(!f.pump_until([&] { return f.compositor.text_input().observed().commits >= 3; }, 20),
           "an unchanged rect sends nothing");

    f.compositor.text_input().leave();
    expect(f.wait_commits(3), "leave produces a commit");
    expect(!f.compositor.text_input().observed().enabled, "the input is disabled on leave");

    f.compositor.text_input().enter();
    expect(f.wait_commits(4), "re-enter commits again");
    seen = f.compositor.text_input().observed();
    expect(seen.enabled && seen.enables == 2, "enabled again");
    expect(seen.x == 100 && seen.width == 1, "the rect survives a re-enable");
}

void check_composition() {
    Fixture f("compose");
    if (f.window == nullptr) {
        return;
    }
    f.compositor.text_input().enter();
    expect(f.wait_commits(1), "enter");

    f.compositor.text_input().preedit_string("ni", 1, 1);
    f.compositor.text_input().done();
    auto events = f.collect(1);
    expect(events.size() == 1 && events[0].type == InputEventType::CompositionStart,
           "the first pre-edit starts the composition");
    expect(!events.empty() && text_of(events[0]) == "ni" && events[0].selection_start == 1,
           "pre-edit text and byte caret");

    // The caret arrives as a byte offset into multi-byte text; the event carries bytes again.
    f.compositor.text_input().preedit_string("\xE4\xBD\xA0"
                                             "ni",
                                             3, 3);
    f.compositor.text_input().done();
    events = f.collect(1);
    expect(events.size() == 1 && events[0].type == InputEventType::CompositionUpdate,
           "a changed pre-edit updates");
    expect(!events.empty() && events[0].selection_start == 3 && events[0].text_size == 5,
           "byte caret preserved through the character conversion");

    // A hidden caret (-1) sits at the end of the pre-edit.
    f.compositor.text_input().preedit_string("abc", -1, -1);
    f.compositor.text_input().done();
    events = f.collect(1);
    expect(!events.empty() && events[0].selection_start == 3, "hidden caret goes to the end");

    f.compositor.text_input().commit_string("\xE4\xBD\xA0\xE5\xA5\xBD");
    f.compositor.text_input().done();
    events = f.collect(2);
    expect(events.size() == 2 && events[0].type == InputEventType::EditText &&
               text_of(events[0]) == "\xE4\xBD\xA0\xE5\xA5\xBD" &&
               events[1].type == InputEventType::CompositionEnd,
           "commit: EditText first, then CompositionEnd");
    expect(f.quiet(), "nothing else follows the commit");
}

void check_commit_without_composition() {
    Fixture f("commit");
    if (f.window == nullptr) {
        return;
    }
    f.compositor.text_input().enter();
    expect(f.wait_commits(1), "enter");
    f.compositor.text_input().commit_string("x");
    f.compositor.text_input().done();
    auto events = f.collect(1);
    expect(events.size() == 1 && events[0].type == InputEventType::EditText &&
               text_of(events[0]) == "x",
           "a bare commit is one EditText");
    expect(f.quiet(), "no composition events for a bare commit");

    // commit_string plus a new pre-edit in one batch: the text lands, the old composition ends and
    // a fresh one starts.
    f.compositor.text_input().preedit_string("a", 1, 1);
    f.compositor.text_input().done();
    (void)f.collect(1);
    f.compositor.text_input().commit_string("A");
    f.compositor.text_input().preedit_string("b", 1, 1);
    f.compositor.text_input().done();
    events = f.collect(3);
    expect(events.size() == 3 && events[0].type == InputEventType::EditText &&
               events[1].type == InputEventType::CompositionEnd &&
               events[2].type == InputEventType::CompositionStart && text_of(events[2]) == "b",
           "commit then restart in one batch");

    // A batch with no pre-edit ends the composition without committing text.
    f.compositor.text_input().done();
    events = f.collect(1);
    expect(events.size() == 1 && events[0].type == InputEventType::CompositionEnd,
           "an empty batch closes the composition");

    // delete_surrounding_text becomes DeleteSurrounding, delivered before the same batch's commit.
    f.compositor.text_input().delete_surrounding_text(2, 1);
    f.compositor.text_input().commit_string("y");
    f.compositor.text_input().done();
    events = f.collect(2);
    expect(events.size() == 2 && events[0].type == InputEventType::DeleteSurrounding &&
               events[0].selection_start == 2 && events[0].selection_end == 1 &&
               events[1].type == InputEventType::EditText && text_of(events[1]) == "y",
           "delete (2 before, 1 after) precedes the commit");
    expect(f.quiet(), "nothing else follows the delete");

    // A done whose serial is stale still delivers the text (dropping it would lose input).
    f.compositor.text_input().commit_string("z");
    f.compositor.text_input().done_with_serial(999);
    events = f.collect(1);
    expect(events.size() == 1 && text_of(events[0]) == "z", "a stale serial still applies");
}

void check_surrounding_and_purpose() {
    Fixture f("surround");
    if (f.window == nullptr) {
        return;
    }
    using tessera::hal::TextInputPurpose;
    using tessera::hal::TextInputSurrounding;
    // Published before the focus arrives: remembered, not sent.
    f.window->set_text_input_surrounding({"h\xC3\xA9llo", 3, 3});
    f.compositor.text_input().enter();
    expect(f.wait_commits(1), "enter");
    auto seen = f.compositor.text_input().observed();
    expect(seen.surrounding == "h\xC3\xA9llo" && seen.cursor == 3 && seen.anchor == 3,
           "the remembered surrounding text is replayed on enable");
    expect(seen.cause == ZWP_TEXT_INPUT_V3_CHANGE_CAUSE_OTHER, "an app edit is cause other");

    f.window->set_text_input_surrounding({"h\xC3\xA9llo", 3, 3});
    expect(!f.pump_until([&] { return f.compositor.text_input().observed().commits >= 2; }, 20),
           "unchanged surrounding text sends nothing");
    f.window->set_text_input_surrounding({"h\xC3\xA9llo!", 3, 7});
    expect(f.wait_commits(2), "a changed selection commits");
    seen = f.compositor.text_input().observed();
    expect(seen.surrounding == "h\xC3\xA9llo!" && seen.cursor == 3 && seen.anchor == 7,
           "cursor and anchor are byte offsets");

    // The surrounding update that follows an input-method edit is flagged as the input method's.
    f.compositor.text_input().delete_surrounding_text(1, 0);
    f.compositor.text_input().done();
    expect(f.collect(1).size() == 1, "delete delivered");
    f.window->set_text_input_surrounding({"\xC3\xA9llo!", 0, 0});
    expect(f.wait_commits(3), "the post-delete text commits");
    seen = f.compositor.text_input().observed();
    expect(seen.cause == ZWP_TEXT_INPUT_V3_CHANGE_CAUSE_INPUT_METHOD, "cause is input method");
    f.window->set_text_input_surrounding({"\xC3\xA9llo", 0, 0});
    expect(f.wait_commits(4), "the next edit commits");
    expect(f.compositor.text_input().observed().cause == ZWP_TEXT_INPUT_V3_CHANGE_CAUSE_OTHER,
           "cause returns to other");

    // Content type follows the focused field.
    f.window->set_text_input_purpose(TextInputPurpose::Password);
    expect(f.wait_commits(5), "purpose commits");
    seen = f.compositor.text_input().observed();
    expect(seen.purpose == ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_PASSWORD &&
               seen.hint == (ZWP_TEXT_INPUT_V3_CONTENT_HINT_SENSITIVE_DATA |
                             ZWP_TEXT_INPUT_V3_CONTENT_HINT_HIDDEN_TEXT),
           "a password field is sensitive");
    f.window->set_text_input_purpose(TextInputPurpose::Email);
    expect(f.wait_commits(6), "purpose change commits");
    seen = f.compositor.text_input().observed();
    expect(seen.purpose == ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_EMAIL &&
               seen.hint == ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE,
           "email purpose, no hint");

    // Focus loss and return replays text and purpose (enable resets compositor-side state).
    const int before = f.compositor.text_input().observed().surrounding_requests;
    f.compositor.text_input().leave();
    expect(f.wait_commits(7), "leave");
    f.compositor.text_input().enter();
    expect(f.wait_commits(8), "re-enter");
    seen = f.compositor.text_input().observed();
    expect(seen.surrounding_requests == before + 1 && seen.surrounding == "\xC3\xA9llo" &&
               seen.purpose == ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_EMAIL,
           "re-enable replays surrounding text and purpose");
}

void check_surrounding_is_bounded() {
    Fixture f("bounded");
    if (f.window == nullptr) {
        return;
    }
    f.compositor.text_input().enter();
    expect(f.wait_commits(1), "enter");
    std::string text;
    for (int index = 0; index < 2000; ++index) {
        text += "\xE4\xBD\xA0"; // 6000 bytes of three-byte characters
    }
    f.window->set_text_input_surrounding({text, 3000, 3000});
    expect(f.wait_commits(2), "oversized surrounding text still commits");
    const auto seen = f.compositor.text_input().observed();
    expect(!seen.surrounding.empty() && seen.surrounding.size() <= 4000 &&
               seen.surrounding.size() % 3 == 0,
           "cut to at most 4000 bytes on a character boundary");
    expect(seen.cursor == 1998 && seen.anchor == 1998, "cursor is relative to the window");
}

void check_long_commit_is_split() {
    Fixture f("long");
    if (f.window == nullptr) {
        return;
    }
    f.compositor.text_input().enter();
    expect(f.wait_commits(1), "enter");
    std::string text;
    for (int index = 0; index < 200; ++index) {
        text += "\xC3\xA9"; // 400 bytes of two-byte characters
    }
    f.compositor.text_input().commit_string(text);
    f.compositor.text_input().done();
    const auto events = f.collect(2);
    expect(events.size() == 2, "a commit larger than one payload becomes two events");
    std::string joined;
    for (const InputEvent& event : events) {
        expect(event.type == InputEventType::EditText && !event.text_truncated, "chunk is whole");
        joined += text_of(event);
    }
    expect(joined == text,
           "the chunks rejoin to the committed text, split on a character boundary");
}

void check_leave_ends_composition() {
    Fixture f("leave");
    if (f.window == nullptr) {
        return;
    }
    f.compositor.text_input().enter();
    expect(f.wait_commits(1), "enter");
    f.compositor.text_input().preedit_string("ka", 2, 2);
    f.compositor.text_input().done();
    (void)f.collect(1);
    f.compositor.text_input().leave();
    const auto events = f.collect(1);
    expect(events.size() == 1 && events[0].type == InputEventType::CompositionEnd,
           "losing text-input focus closes the pre-edit");
    expect(f.quiet(), "the abandoned pre-edit is not committed");
    expect(f.wait_commits(2) && !f.compositor.text_input().observed().enabled, "disabled");
}

void check_no_queue_is_safe() {
    Fixture f("noqueue");
    if (f.window == nullptr) {
        return;
    }
    f.window->set_input_queue(nullptr);
    f.compositor.text_input().enter();
    f.compositor.text_input().preedit_string("a", 1, 1);
    f.compositor.text_input().commit_string("b");
    f.compositor.text_input().done();
    f.compositor.text_input().leave();
    expect(f.wait_commits(2), "the window survives IME events with no queue");
}

} // namespace

int main() {
    check_enable_and_rect();
    check_composition();
    check_commit_without_composition();
    check_surrounding_and_purpose();
    check_surrounding_is_bounded();
    check_long_commit_is_split();
    check_leave_ends_composition();
    check_no_queue_is_safe();
    if (failures == 0) {
        tessera::testing::out() << "window_wayland_text_input: ok\n";
    }
    return failures == 0 ? 0 : 1;
}

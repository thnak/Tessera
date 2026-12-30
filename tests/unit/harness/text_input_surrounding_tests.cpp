// SPDX-License-Identifier: MIT
//
// The input method's text context (issue #1130): the focused field's surrounding text, byte
// cursor/anchor and purpose reach the window on change only (a password publishes no text), and a
// DeleteSurrounding event deletes around the caret as one committed edit with one TextChange.

#include "fake_hal.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"
#include "window_text_input_surrounding.hpp"

#include <string>

namespace {

using namespace tessera;
using harness::testing::FakeWindow;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "text_input_surrounding: " << message << "\n";
        ++failures;
    }
    return condition;
}

ui::InputEvent delete_event(std::uint32_t before, std::uint32_t after) {
    ui::InputEvent event;
    event.type = ui::InputEventType::DeleteSurrounding;
    event.selection_start = before;
    event.selection_end = after;
    return event;
}

void count_change(void* context, const ui::Event&) {
    ++*static_cast<int*>(context);
}

} // namespace

int main() {
    FakeWindow window;
    ui::Node root(1);
    ui::Node& field = root.add_child(std::make_unique<ui::Node>(2));
    ui::PaintData data;
    data.kind = ui::PaintKind::Text;
    field.set_paint_data(std::move(data));

    ui::text::EditController controller;
    ui::text::TextInputRuntime runtime(controller);
    runtime.attach(&field);
    int changes = 0;
    field.bind_event(ui::EventType::TextChange, &count_change, &changes);
    (void)controller.set_text("h\xC3\xA9llo world");
    controller.buffer().set_caret(6); // after "héllo" (6 bytes)

    app::detail::TextInputSurroundingState state;
    using app::detail::apply_delete_surrounding;
    using app::detail::sync_text_input_surrounding;

    // Unfocused: nothing published, nothing deleted.

    expect(!sync_text_input_surrounding(window, &field, state),
           "unfocused field publishes nothing");
    expect(!apply_delete_surrounding(&field, delete_event(1, 1)), "unfocused field ignores delete");
    expect(controller.buffer().text() == "h\xC3\xA9llo world", "text untouched");

    field.set_pseudo_state(ui::style::PseudoState::Focus, true);
    expect(sync_text_input_surrounding(window, &field, state), "focus publishes");
    expect(window.last_surrounding().text == "h\xC3\xA9llo world" &&
               window.last_surrounding().cursor == 6 && window.last_surrounding().anchor == 6,
           "text and byte cursor published");
    expect(window.last_purpose() == hal::TextInputPurpose::Normal && window.purpose_requests() == 1,
           "purpose published once");
    expect(!sync_text_input_surrounding(window, &field, state), "static field is quiet");
    expect(window.surrounding_requests() == 1, "one surrounding request so far");

    // Delete one byte before and one after the caret: one edit, one change.
    expect(apply_delete_surrounding(&field, delete_event(1, 1)), "delete consumed");
    expect(controller.buffer().text() == "h\xC3\xA9llworld", "range removed around the caret");
    expect(changes == 1, "exactly one TextChange");
    expect(controller.committed_edit_count() == 1, "one committed edit");
    expect(sync_text_input_surrounding(window, &field, state), "edit republishes");
    expect(window.last_surrounding().text == std::string(controller.buffer().text()),
           "published text follows the buffer");

    // Stale counts clamp to the buffer instead of failing.
    controller.buffer().set_caret(2);
    expect(apply_delete_surrounding(&field, delete_event(1000, 1000)), "oversized counts clamp");
    expect(controller.buffer().empty(), "everything around the caret was removed");
    expect(!apply_delete_surrounding(&field, delete_event(5, 5)),
           "empty buffer: nothing to delete");
    expect(changes == 2, "no TextChange for the empty delete");

    // Read-only fields refuse.
    (void)controller.set_text("abc");
    controller.set_read_only(true);
    controller.buffer().set_caret(1);
    expect(!apply_delete_surrounding(&field, delete_event(1, 0)), "read-only refuses");
    expect(controller.buffer().text() == "abc", "read-only text untouched");
    controller.set_read_only(false);

    // A password field publishes the purpose but never its text.
    runtime.set_purpose(hal::TextInputPurpose::Password);
    expect(sync_text_input_surrounding(window, &field, state), "purpose change publishes");
    expect(window.last_purpose() == hal::TextInputPurpose::Password, "password purpose sent");
    expect(window.last_surrounding().text.empty(), "a secret never reaches the input method");

    // The `secure` flag alone is enough, and toggling it (a reveal button) republishes.
    runtime.set_purpose(hal::TextInputPurpose::Normal);
    expect(sync_text_input_surrounding(window, &field, state), "back to a normal field");
    controller.set_secure(true);
    expect(sync_text_input_surrounding(window, &field, state), "secure publishes");
    expect(window.last_purpose() == hal::TextInputPurpose::Password, "secure sends Password");
    expect(window.last_surrounding().text.empty(), "and no text");
    controller.set_secure(false);
    expect(sync_text_input_surrounding(window, &field, state), "reveal publishes");
    expect(window.last_purpose() == hal::TextInputPurpose::Normal, "reveal restores the purpose");
    expect(window.last_surrounding().text == "abc", "and the text");

    // Losing focus forgets the field; regaining republishes.
    field.set_pseudo_state(ui::style::PseudoState::Focus, false);
    expect(window.text_input_active(), "a focused field activates the window's text input");
    expect(!sync_text_input_surrounding(window, &field, state), "blur publishes nothing");
    expect(!window.text_input_active(), "blur deactivates the window's text input");
    expect(!sync_text_input_surrounding(window, &field, state) && window.active_requests() == 2,
           "deactivation is sent once");
    const std::size_t before = window.surrounding_requests();
    field.set_pseudo_state(ui::style::PseudoState::Focus, true);
    expect(sync_text_input_surrounding(window, &field, state), "refocus republishes");
    expect(window.surrounding_requests() == before + 1, "one request on refocus");

    if (failures == 0) {
        tessera::testing::out() << "text_input_surrounding: ok\n";
    }
    return failures;
}

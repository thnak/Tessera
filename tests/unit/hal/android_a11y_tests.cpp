// SPDX-License-Identifier: MIT
//
// The Android accessibility mapping (issue #189): no Android SDK, no JNI, no device.
//
// What it proves is what a device lane cannot see cheaply: that a decorative node is skipped, that
// a text field's content is reported as its value rather than its label, and that the enabled flag
// is the inverse of the engine's disabled state.

#include "android_a11y_mapping.hpp"
#include "tessera/testing/err_stream.hpp"

namespace {

namespace android = tessera::hal::android;
using tessera::ui::a11y::A11yNode;
using tessera::ui::a11y::Action;
using tessera::ui::a11y::Role;
using tessera::ui::a11y::State;

int failures = 0;

void check(bool condition, const char* name) {
    if (!condition) {
        tessera::testing::err() << "FAIL " << name << "\n";
        ++failures;
    }
}

// A node with a role and no text.
A11yNode node_of(Role role) {
    A11yNode node;
    node.role = role;
    return node;
}

// Fills `name`/`value` with short ASCII strings, which is what the snapshot carries.
void set_text(A11yNode& node, const char* name, const char* value = "") {
    std::size_t i = 0;
    for (; name[i] != '\0' && i < node.name().size(); ++i) {
        node.name_mut()[i] = name[i];
    }
    i = 0;
    for (; value[i] != '\0' && i < node.value().size(); ++i) {
        node.value_mut()[i] = value[i];
    }
}

bool has(const android::A11yActionList& list, android::A11yAction action) {
    return android::actions_contain(list, action);
}

} // namespace

int main() {
    // --- The role-to-class-name table ---------------------------------------------------------
    check(std::string_view(android::class_name_for(Role::Button)) == "android.widget.Button",
          "a button announces as the platform's button");
    check(std::string_view(android::class_name_for(Role::TextField)) == "android.widget.EditText",
          "a text field announces as an edit text");
    check(std::string_view(android::class_name_for(Role::Checkbox)) == "android.widget.CheckBox",
          "a checkbox announces as a checkbox");
    check(std::string_view(android::class_name_for(Role::ScrollView)) ==
              "android.widget.ScrollView",
          "a scroll view announces as one");
    // A decorative node has no class name: it is not emitted.
    check(android::class_name_for(Role::Presentation) == nullptr,
          "a decorative node has no class name");

    // --- Emission -----------------------------------------------------------------------------
    check(!android::emits_node(Role::Presentation), "a decorative node is not emitted");
    check(android::emits_node(Role::Button), "a button is emitted");
    check(android::emits_node(Role::Generic), "a generic node is emitted");
    // kCount is not a role; emitting it would be a bug.
    check(!android::emits_node(Role::kCount), "the count sentinel is not emitted");

    // --- Actions ------------------------------------------------------------------------------
    // The platform's ids are wire values, not ours: ACTION_FOCUS is 1 and ACTION_CLICK is 16, so a
    // mapping that numbered them in enum order would turn a click into a focus request. These
    // assertions pin the real values so a refactor cannot quietly renumber them.
    check(static_cast<std::int32_t>(android::A11yAction::Focus) == 1, "ACTION_FOCUS is 1");
    check(static_cast<std::int32_t>(android::A11yAction::Click) == 16, "ACTION_CLICK is 16");
    check(static_cast<std::int32_t>(android::A11yAction::LongClick) == 32,
          "ACTION_LONG_CLICK is 32");
    check(static_cast<std::int32_t>(android::A11yAction::ScrollForward) == 4096,
          "ACTION_SCROLL_FORWARD is 4096");
    check(static_cast<std::int32_t>(android::A11yAction::SetText) == 2097152,
          "ACTION_SET_TEXT is 2097152");
    check(android::actions_for(Action::None).count == 0, "no actions maps to no ids");
    {
        const android::A11yActionList list = android::actions_for(Action::Press);
        check(has(list, android::A11yAction::Click), "press implies click");
        check(has(list, android::A11yAction::LongClick), "press implies long click");
        check(!has(list, android::A11yAction::SetText), "press does not imply set text");
    }
    {
        const android::A11yActionList list = android::actions_for(Action::SetValue);
        check(has(list, android::A11yAction::SetText), "set value implies set text");
        check(has(list, android::A11yAction::SetSelection), "and set selection");
    }
    {
        const android::A11yActionList list = android::actions_for(Action::Scroll);
        check(has(list, android::A11yAction::ScrollForward), "scroll implies scroll forward");
        check(has(list, android::A11yAction::ScrollBackward), "and scroll backward");
    }
    {
        const android::A11yActionList list = android::actions_for(Action::Press | Action::Scroll);
        check(has(list, android::A11yAction::Click), "a combined set keeps click");
        check(has(list, android::A11yAction::ScrollForward), "and scroll");
    }
    // The largest set one node can carry must fit the array, or a control would silently lose an
    // action and a screen reader would stop offering it.
    {
        const android::A11yActionList all =
            android::actions_for(Action::Press | Action::Focus | Action::SetValue | Action::Scroll);
        check(!all.overflowed, "the full action set fits the list");
        check(all.count == 7, "and produces seven ids");
    }

    // --- States -------------------------------------------------------------------------------
    // Disabled is the one state whose sense is inverted: the engine records "disabled", the
    // platform asks "enabled". Getting this backwards leaves a disabled control usable by a screen
    // reader.
    {
        A11yNode node = node_of(Role::Button);
        check(android::describe(node).enabled, "a node with no Disabled state is enabled");
        node.states = State::Disabled;
        check(!android::describe(node).enabled, "a Disabled node is not enabled");
    }
    {
        A11yNode node = node_of(Role::Button);
        node.states = State::Focusable;
        check(android::describe(node).focusable, "Focusable makes it focusable");
        node.states = State::Focused;
        check(android::describe(node).focusable, "and so does Focused");
    }
    {
        A11yNode node = node_of(Role::ListItem);
        node.states = State::Selected;
        check(android::describe(node).selected, "Selected is carried");
    }

    // --- Checkable is derived from the ROLE, not only the state -------------------------------
    // A TextView with a stale Checked bit must not announce as a checkbox.
    {
        A11yNode text = node_of(Role::Text);
        text.states = State::Checked;
        const android::A11yNodeInfo info = android::describe(text);
        check(!info.checkable, "text is not checkable even with a Checked bit");
        check(!info.checked, "and does not report checked");
    }
    {
        A11yNode box = node_of(Role::Checkbox);
        box.states = State::Checked;
        const android::A11yNodeInfo info = android::describe(box);
        check(info.checkable, "a checkbox is checkable");
        check(info.checked, "and reports its checked state");
    }

    // --- A text field reports its content as the VALUE ---------------------------------------
    // Reporting the typed content as the name makes a screen reader announce it as the control's
    // label, which is the wrong side of the announcement.
    {
        A11yNode field = node_of(Role::TextField);
        set_text(field, "Email", "me@example.com");
        const android::A11yNodeInfo info = android::describe(field);
        check(info.editable, "a text field is editable");
        check(info.text == "Email", "the name is the label");
        check(info.description == "me@example.com", "the typed content is the value");
    }
    // A non-editable node keeps its description as the description.
    {
        A11yNode button = node_of(Role::Button);
        set_text(button, "Save", "ignored");
        const android::A11yNodeInfo info = android::describe(button);
        check(!info.editable, "a button is not editable");
        check(info.text == "Save", "the name is the text");
    }

    // --- `aria-invalid` is `setContentInvalid` -------------------------------------------------
    {
        A11yNode field = node_of(Role::TextField);
        field.states = State::Invalid;
        check(android::describe(field).content_invalid, "an invalid field reports content invalid");
        check(!android::describe(node_of(Role::TextField)).content_invalid,
              "a field without the state is not content invalid");
    }

    // --- Scrolling ----------------------------------------------------------------------------
    {
        A11yNode list = node_of(Role::List);
        list.actions = Action::Scroll;
        check(android::describe(list).scrollable, "a node with a scroll action is scrollable");
        check(!android::describe(node_of(Role::List)).scrollable,
              "a list without the action is not");
    }

    // --- The reverse direction: what a screen reader sends back -------------------------------
    // This is the direction that fails silently: the platform echoes the id it was offered, so a
    // wrong answer here is a control that does nothing when double-tapped.
    {
        using android::A11yAction;
        check(android::engine_action_for(static_cast<std::int32_t>(A11yAction::Click)) ==
                  Action::Press,
              "a click is a press");
        check(android::engine_action_for(static_cast<std::int32_t>(A11yAction::LongClick)) ==
                  Action::Press,
              "and so is a long click, which the engine has no separate dispatch for");
        // Not a power of two, and not adjacent to Click: the id has to be read, not guessed.
        check(android::engine_action_for(static_cast<std::int32_t>(A11yAction::ScrollForward)) ==
                  Action::Scroll,
              "scroll forward is a scroll");
        check(android::engine_action_for(static_cast<std::int32_t>(A11yAction::SetText)) ==
                  Action::SetValue,
              "set text is a value write");
        check(android::engine_action_for(static_cast<std::int32_t>(A11yAction::Focus)) ==
                  Action::Focus,
              "focus is a focus");
        // The platform's own bookkeeping is not an engine action, and faking one would move focus
        // the app never asked to move.
        check(android::engine_action_for(static_cast<std::int32_t>(A11yAction::Select)) ==
                  Action::None,
              "select is not an engine action");
        check(android::engine_action_for(static_cast<std::int32_t>(A11yAction::ClearSelection)) ==
                  Action::None,
              "and neither is clear selection");
        check(android::engine_action_for(0) == Action::None, "no id is no action");
        // An id the platform does not define must not become an action by accident.
        check(android::engine_action_for(12345) == Action::None, "an unknown id is no action");
    }

    // --- The round trip ----------------------------------------------------------------------
    // Every id the engine offers must map back to an engine action, or a screen reader is offered
    // something that does nothing when activated.
    {
        using android::A11yAction;
        const Action all = Action::Press | Action::Focus | Action::SetValue | Action::Scroll;
        const android::A11yActionList offered = android::actions_for(all);
        for (std::size_t i = 0; i < offered.count; ++i) {
            const auto id = static_cast<std::int32_t>(offered.actions[i]);
            check(android::engine_action_for(id) != Action::None,
                  "every offered action id maps back to an engine action");
        }
    }

    // --- A collection item reports where it sits ---------------------------------------------
    // The platform turns these into `CollectionItemInfo`/`CollectionInfo`, which is what makes a
    // screen reader say "3 of 40" (accessibility spec section 5).
    {
        A11yNode item = node_of(Role::ListItem);
        item.collection_mut().set_size = 40;
        item.collection_mut().pos_in_set = 3;
        const android::A11yNodeInfo described = android::describe(item);
        check(described.is_collection_item, "a node in a collection is a collection item");
        check(described.pos_in_set == 3, "and reports its 1-based position");
        check(described.set_size == 40, "and the collection's item count");

        // A node outside one is not an item, and the flag is what says so: an empty collection has
        // `set_size == 0` too, so the size alone cannot distinguish the two.
        A11yNode plain = node_of(Role::ListItem);
        const android::A11yNodeInfo plain_info = android::describe(plain);
        check(!plain_info.is_collection_item, "a node outside a collection is not an item");
        check(plain_info.set_size == 0, "and has no set size");
    }

    // --- Static-text selection (issue #1326 tail T3b) ----------------------------------------
    // The snapshot carries selection as UTF-8 bytes; Android's node selection is in UTF-16 code
    // units. The multibyte cases are the whole point: a byte-for-unit copy puts the range in the
    // wrong place on any non-ASCII string.
    {
        using tessera::ui::a11y::ProviderAnswer;
        // "héllo": h + 2-byte é + llo. Bytes [1, 3) select the é, which is one UTF-16 unit.
        ProviderAnswer answer;
        answer.role = Role::Text;
        answer.text = "h\xC3\xA9llo";
        answer.has_selection = true;
        answer.selection_begin = 1;
        answer.selection_end = 3;
        const android::A11yNodeInfo info = android::describe_node(answer);
        check(info.has_selection, "a segment is exposed as a selection");
        check(info.selection_start == 1, "its byte offset becomes a UTF-16 offset");
        check(info.selection_end == 2, "and the 2-byte character is one unit");

        // "a😀b": the emoji is 4 UTF-8 bytes and TWO UTF-16 units (a surrogate pair).
        answer.text = "a\xF0\x9F\x98\x80"
                      "b";
        answer.selection_begin = 1;
        answer.selection_end = 5;
        const android::A11yNodeInfo emoji = android::describe_node(answer);
        check(emoji.selection_start == 1, "an emoji starts after one unit");
        check(emoji.selection_end == 3, "and occupies a surrogate pair, two units");
    }
    {
        // No segment: the node keeps today's answer exactly. A zero-initialized start/end must not
        // read as a collapsed caret at 0.
        using tessera::ui::a11y::ProviderAnswer;
        ProviderAnswer answer;
        answer.role = Role::Text;
        answer.text = "plain";
        const android::A11yNodeInfo info = android::describe_node(answer);
        check(!info.has_selection, "a node with no segment has no selection");
        check(info.selection_start == 0 && info.selection_end == 0,
              "and its offsets keep their defaults");
    }
    {
        // An editable field's selection belongs to the editing runtime, so the pull answer never
        // exposes one here even if a segment were published for it.
        using tessera::ui::a11y::ProviderAnswer;
        ProviderAnswer answer;
        answer.role = Role::TextField;
        answer.text = "Email";
        answer.editable = true;
        answer.has_selection = true;
        answer.selection_begin = 0;
        answer.selection_end = 2;
        const android::A11yNodeInfo info = android::describe_node(answer);
        check(!info.has_selection, "an editable field does not expose a static selection");
        const auto translation = android::static_selection_for(info, 0, 2);
        check(translation.route == android::StaticSelectionRoute::Editable,
              "and its ACTION_SET_SELECTION stays on the editing-runtime path");
    }

    // --- ACTION_SET_SELECTION conversion for static text -------------------------------------
    {
        android::A11yNodeInfo info;
        info.text = "a\xF0\x9F\x98\x80"
                    "b";
        // UTF-16 [1, 3) is the emoji, which is UTF-8 bytes [1, 5).
        const auto translation = android::static_selection_for(info, 1, 3);
        check(translation.route == android::StaticSelectionRoute::Range,
              "a static range is converted, not refused");
        check(translation.request.begin == 1, "the start is a UTF-8 byte offset");
        check(translation.request.end == 5, "and the end covers the whole surrogate pair");
        check(translation.request.kind == tessera::ui::a11y::TextSelectionRequest::Range,
              "a non-empty range is a Range request");

        // Clamped to the text, swapped when reversed, collapsed when empty - the same rules UIA's
        // `Select` applies. A platform that names a range past the text gets the end, not a lie.
        const auto clamped = android::static_selection_for(info, 0, 99);
        check(clamped.request.begin == 0 && clamped.request.end == info.text.size(),
              "an out-of-range end clamps to the text's length");
        const auto reversed = android::static_selection_for(info, 3, 1);
        check(reversed.request.begin == 1 && reversed.request.end == 5,
              "a reversed range is swapped");
        const auto caret = android::static_selection_for(info, 2, 2);
        check(caret.request.kind == tessera::ui::a11y::TextSelectionRequest::Caret,
              "an empty range is a caret");
        check(caret.request.begin == 5 && caret.request.end == 5,
              "and a UTF-16 offset inside a surrogate pair rounds out, not in");
        const auto negative = android::static_selection_for(info, -1, 2);
        check(negative.route == android::StaticSelectionRoute::Rejected,
              "a negative offset is refused rather than invented");
    }
    {
        // The conversions in both directions, pinned directly: floor at a split byte, ceil at a
        // split surrogate pair.
        const std::string_view text = "a\xF0\x9F\x98\x80"
                                      "b";
        check(android::android_offset_from_utf8(text, 0) == 0, "byte 0 is unit 0");
        check(android::android_offset_from_utf8(text, 1) == 1, "the ASCII prefix is one unit");
        check(android::android_offset_from_utf8(text, 2) == 1,
              "a byte inside the emoji floors at its start");
        check(android::android_offset_from_utf8(text, 5) == 3, "the emoji is two units");
        check(android::android_offset_from_utf8(text, 99) == 4, "and past the end clamps");
        check(android::utf8_offset_from_android(text, -1) == 0, "a negative unit offset is zero");
        check(android::utf8_offset_from_android(text, 1) == 1, "unit 1 is byte 1");
        check(android::utf8_offset_from_android(text, 2) == 5,
              "a unit offset inside the pair rounds to the next code point");
        check(android::utf8_offset_from_android(text, 3) == 5, "unit 3 is after the emoji");
        check(android::utf8_offset_from_android(text, 99) == text.size(),
              "past the end clamps to the text's length");
    }

    if (failures != 0) {
        tessera::testing::err() << "android_a11y: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "android_a11y: ok\n";
    return 0;
}

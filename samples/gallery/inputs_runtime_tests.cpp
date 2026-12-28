// SPDX-License-Identifier: MIT

// Headless interaction test of the library TextField, TextAreaField, List and ListItem (issue #240,
// ADR-047 item 10), through the generated `InputsPage` and the real `InputRouter`: typing reaches
// the field's own edit buffer and the caller's payload-free `onChange`, Enter breaks a line in a
// multi-line field, a disabled field reports it, and the accessibility contract (role, name,
// required, list and listitem) holds. No GPU, no clock.

#include "InputsPage.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;
namespace key = tessera::ui::key;

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string aria(const ui::Node& node, std::string_view name) {
    for (const ui::AriaAttribute& attribute : node.aria_attributes()) {
        if (attribute.name == name) {
            return std::string(attribute.value);
        }
    }
    return "<absent>";
}

bool has_class(const ui::Node& node, std::string_view name) {
    std::string_view rest = node.class_name();
    while (!rest.empty()) {
        const std::size_t end = rest.find(' ');
        if (rest.substr(0, end) == name) {
            return true;
        }
        rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
    }
    return false;
}

void collect_part(ui::Node& node, std::string_view part, std::vector<ui::Node*>& out) {
    if (node.part() == part) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect_part(*child, part, out);
    }
}

void collect(ui::Node& node, std::string_view role, std::vector<ui::Node*>& out) {
    // The intrinsic text fields carry their `textbox` role by kind, not as an explicit attribute.
    const bool field = role == "textbox" &&
                       (node.element_kind() == "TextInput" || node.element_kind() == "TextArea");
    if (field || node.role() == role) {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect(*child, role, out);
    }
}

// The nearest ancestor that carries the `ttf` class: the field's root, which holds the state
// classes.
ui::Node* field_root(ui::Node& input) {
    for (ui::Node* node = input.parent(); node != nullptr; node = node->parent()) {
        if (has_class(*node, "ttf")) {
            return node;
        }
    }
    return nullptr;
}

ui::InputEvent keyboard(ui::InputEventType type, ui::KeyCode code) {
    ui::InputEvent event;
    event.type = type;
    event.key = code;
    return event;
}

// Whether any node under `node` paints exactly `text`.
bool shows(const ui::Node& node, std::string_view text) {
    const std::optional<ui::PaintData>& paint = node.paint_data();
    if (paint && paint->text == text) {
        return true;
    }
    for (const auto& child : node.children()) {
        if (shows(*child, text)) {
            return true;
        }
    }
    return false;
}

// Fields in page order: Display name, Email, Disabled, Bio (the TextArea).
enum Index { kName, kEmail, kDisabled, kBio, kCode };

struct Fixture {
    Fixture() {
        page.build(root);
        page.mount();
        page.attach_scheduler(scheduler);
        page.apply_props();
        scheduler.flush();
        collect(root, "textbox", boxes);
        router.focus_manager().set_root(root);
    }

    void press(ui::KeyCode code) {
        router.dispatch(root, keyboard(ui::InputEventType::KeyDown, code));
        router.dispatch(root, keyboard(ui::InputEventType::KeyUp, code));
        scheduler.flush();
    }

    void type(char character) {
        ui::InputEvent event;
        event.type = ui::InputEventType::Text;
        event.text_codepoint = static_cast<std::uint32_t>(character);
        router.dispatch(root, event);
        scheduler.flush();
    }

    void focus(std::size_t index) {
        router.focus_manager().request_focus(boxes[index]);
        scheduler.flush();
    }

    bool focused(std::size_t index) {
        return router.focus_manager().focused() == boxes[index];
    }

    ui::Node root{1000};
    ui::UpdateScheduler scheduler;
    gallery::InputsPage page;
    std::vector<ui::Node*> boxes;
    ui::InputRouter router;
};

} // namespace

int main() {
    Fixture f;
    check(f.boxes.size() == 5, "five text fields: " + std::to_string(f.boxes.size()));
    if (f.boxes.size() != 5) {
        return 1;
    }

    // Accessibility contract: every field is a named textbox; the first is required.
    const char* const names[] = {"Display name", "Email", "Disabled", "Bio", "Code"};
    for (std::size_t i = 0; i < f.boxes.size(); ++i) {
        check(aria(*f.boxes[i], "aria-label") == names[i],
              std::string("field ") + names[i] + " is named by its label");
    }
    check(aria(*f.boxes[kName], "aria-required") == "true", "a required field reports it");
    check(aria(*f.boxes[kEmail], "aria-required") != "true", "an optional field does not");
    check(f.boxes[kBio]->element_kind() == "TextArea", "the Bio field is a TextArea");
    check(f.boxes[kName]->element_kind() == "TextInput", "the Display name field is a TextInput");

    // State classes: only the field with an error is invalid; only the disabled one is dimmed.
    ui::Node* name_root = field_root(*f.boxes[kName]);
    ui::Node* email_root = field_root(*f.boxes[kEmail]);
    ui::Node* off_root = field_root(*f.boxes[kDisabled]);
    check(name_root != nullptr && email_root != nullptr && off_root != nullptr,
          "each field has a ttf root");
    if (name_root == nullptr || email_root == nullptr || off_root == nullptr) {
        return 1;
    }
    check(has_class(*email_root, "ttf-invalid") && !has_class(*name_root, "ttf-invalid"),
          "only the field with an error is invalid");
    check(has_class(*off_root, "ttf-disabled") && !has_class(*name_root, "ttf-disabled"),
          "only the disabled field is dimmed");

    // The label and the help/error texts are the shared `field-label`/`field-status` parts (#240),
    // so a theme styles every field's label and status once, whichever component renders it.
    std::vector<ui::Node*> parts;
    collect_part(*name_root, "field-label", parts);
    check(parts.size() == 1, "the name field's label is the field-label part");
    parts.clear();
    collect_part(*email_root, "field-status", parts);
    check(!parts.empty(), "the invalid field's help/error texts are field-status parts");
    check(aria(*f.boxes[kDisabled], "aria-disabled") == "true", "a disabled field reports it");

    // Typing reaches the caller's onChange once per committed edit and the field's own state;
    // focus and blur reach the field's root box (bubbling Focus/Blur, issue #1083).
    check(f.page.edits() == 0, "the page starts with no edits");
    f.focus(kName);
    check(f.focused(kName), "focus moves to the field");
    check(f.page.edits() == 1, "focusing the field calls onFocus");
    f.type('!');
    check(f.page.edits() == 2, "typing calls onChange");
    f.type('?');
    check(f.page.edits() == 3, "each edit calls onChange once");
    check(f.page.child_3().text_input_editor(0).buffer().text() == "Ada Lovelace!?",
          "the field's edit buffer holds the typed text");
    f.press(key::kEnter);
    check(f.page.edits() == 3, "Enter does not edit a single-line field");

    // A disabled field never edits: its text stays the default.
    check(f.page.child_5().text_input_editor(0).buffer().text() == "Unavailable",
          "a disabled field keeps its text");

    // The multi-line field edits and breaks lines on Enter; moving focus between the two fields
    // calls the first field's onBlur and the second field's onFocus.
    f.focus(kBio);
    check(f.focused(kBio), "focus moves to the TextArea");
    check(f.page.edits() == 5, "blur and focus call both fields' handlers");
    f.type('a');
    check(f.page.edits() == 6, "typing in the TextArea calls onChange");
    f.press(key::kEnter);
    check(f.page.edits() == 7, "Enter in the TextArea inserts a line break, which is an edit");
    check(f.page.child_6().text_input_editor(0).buffer().text() == "Wrote the first program.a\n",
          "the TextArea buffer holds the typed text and the line break");
    f.focus(kEmail);
    check(f.focused(kEmail), "focus moves to the email field");
    check(f.page.edits() == 8, "leaving the TextArea calls its onBlur");
    check(shows(f.root, "Bio: Wrote the first program.a\n"),
          "onChange carried the TextArea's text");
    f.type('.');
    check(shows(f.root, "Email: ada@analytical."), "onChange carried the TextField's text");

    // A controlled field shows its `value`: the caller takes up to four characters, so a fifth is
    // undone (also when it is the same key again), and an outside change replaces the text.
    f.focus(kCode);
    for (const char character : std::string_view("abcd")) {
        f.type(character);
    }
    const auto code = [&]() {
        return std::string(f.page.child_7().text_input_editor(0).buffer().text());
    };
    check(code() == "abcd", "accepted edits stay: " + code());
    f.type('e');
    check(code() == "abcd", "a rejected edit is undone: " + code());
    f.type('e');
    check(code() == "abcd", "and so is the same one again: " + code());
    check(f.boxes[kCode]->paint_data()->text == "abcd", "the painted text follows");
    std::vector<ui::Node*> buttons;
    collect(f.root, "button", buttons);
    check(buttons.size() == 1, "one clear button");
    if (buttons.size() == 1) {
        ui::Event click;
        click.type = ui::EventType::Click;
        ui::dispatch_event_to(*buttons[0], click);
        f.scheduler.flush();
        check(code().empty(), "an outside change replaces the text: " + code());
    }

    // List: a named list of three items; the selected one is current.
    std::vector<ui::Node*> lists;
    std::vector<ui::Node*> items;
    collect(f.root, "list", lists);
    collect(f.root, "listitem", items);
    check(lists.size() == 1 && aria(*lists[0], "aria-label") == "Recent files", "one named list");
    check(items.size() == 3, "three list items");
    if (items.size() == 3) {
        check(has_class(*items[0], "tli-on") && has_class(*items[1], "tli-off"),
              "the selected item carries the on part");
        check(!items[0]->focusable(), "a list item is not a control");
    }

    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "inputs_runtime: ok\n";
    return 0;
}

// SPDX-License-Identifier: MIT

// A form-bound TextInput/TextArea paints its own text: the generated widget has no `value` prop, so
// the form binding has to give the node the text payload the edit runtime publishes into. Seeds,
// typing, reset, the placeholder and a secure field, over the generated `FormPage` and
// `NativeFieldPage`. No GPU; tests/gpu/form_field_text_tests.cpp checks the pixels.

#include "FormPage.hpp"
#include "NativeFieldPage.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/forms/form_model.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check_eq(std::string_view actual, std::string_view expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

std::string_view paint_text(const ui::Node& node) {
    return node.paint_data() ? node.paint_data()->text : std::string_view("<none>");
}

std::string_view placeholder(const ui::Node& node) {
    if (!node.paint_data() || !node.paint_data()->decoration()) {
        return "<none>";
    }
    return node.paint_data()->decoration()->placeholder;
}

ui::Node* find_kind(ui::Node& node, std::string_view kind, int& skip) {
    if (node.element_kind() == kind && skip-- == 0) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_kind(*child, kind, skip)) {
            return found;
        }
    }
    return nullptr;
}

ui::Node* widget(ui::Node& root, std::string_view kind, int index) {
    return find_kind(root, kind, index);
}

// Commits text into a focused field the way the input method does: an EditText event on the node.
void type(ui::Node& node, std::string_view value) {
    node.set_pseudo_state(tessera::ui::style::PseudoState::Focus);
    ui::Event event;
    event.type = ui::EventType::EditText;
    event.set_text(value);
    (void)ui::dispatch_event_to(node, event);
}

void test_seed_typing_and_reset_paint_in_the_widget() {
    demo::FormPage page;
    ui::Node root(1);
    page.build(root);
    page.mount();
    ui::Node* email = widget(root, "TextInput", 0);
    ui::Node* age = widget(root, "TextInput", 1);
    ui::Node* bio = widget(root, "TextArea", 0);
    if (email == nullptr || age == nullptr || bio == nullptr) {
        check_eq("missing", "built", "the three widgets exist");
        return;
    }
    check_eq(paint_text(*age), "0", "the `initial` seed paints in the widget");
    check_eq(paint_text(*email), "", "an empty field paints no text");
    check_eq(placeholder(*email), "you@example.com", "the state-driven placeholder shows");
    check_eq(placeholder(*bio), "About you", "the TextArea placeholder shows");
    page.set_hint("name@host");
    page.update();
    check_eq(placeholder(*email), "name@host", "the placeholder follows its state");

    type(*email, "ab");
    check_eq(paint_text(*email), "ab", "typed text paints in the widget");
    check_eq(page.form_2().field("email")->value.text, "ab", "typing reached the controller");
    type(*bio, "hi");
    check_eq(paint_text(*bio), "hi", "typed text paints in the TextArea");

    type(*age, "7");
    page.reset_form_2();
    check_eq(paint_text(*age), "0", "reset paints the seed again");
    check_eq(paint_text(*email), "", "reset clears the typed text");
    page.unmount();
}

void test_a_secure_field_never_paints_its_value() {
    demo::NativeFieldPage page;
    ui::Node root(2);
    page.build(root);
    page.mount();
    ui::Node* input = widget(root, "TextInput", 0);
    if (input == nullptr) {
        check_eq("missing", "built", "the secure widget exists");
        return;
    }
    type(*input, "a@b");
    check_eq(paint_text(*input), "\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2",
             "one bullet per character");
    check_eq(page.form_1().field("email")->value.text, "a@b", "the controller holds the value");
    // The Field prints its `value` above the widget; a secret is not printed there.
    ui::Node& field_view = *input->parent();
    check_eq(paint_text(*field_view.children()[1]), "", "the Field's value line stays empty");
    page.unmount();
}

} // namespace

int main() {
    test_seed_typing_and_reset_paint_in_the_widget();
    test_a_secure_field_never_paints_its_value();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "forms text paint runtime tests passed\n";
    return 0;
}

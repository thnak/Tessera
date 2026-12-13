// SPDX-License-Identifier: MIT

// Runtime proof of the synthesized native Field (issue #1140 item 1): a label + bare
// `<input name required pattern>` inside a `<form>` lowers onto a library `Field`, and the
// generated binding seeds it by name, carries the required + glob pattern rules, routes
// edits, and submits exactly like an explicit `<Field>`. Split from
// forms_codegen_runtime_tests.cpp at the file-size limit.

#include "NativeFieldPage.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/forms/form_model.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;
namespace forms = tessera::ui::forms;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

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

void dispatch_text(ui::Node& node, const std::string& value) {
    ui::Event event;
    event.type = ui::EventType::TextChange;
    event.text_view = value.data();
    event.text_view_size = static_cast<std::uint32_t>(value.size());
    check(ui::dispatch_event_to(node, event), "the generated TextChange binding dispatched");
}

void click(ui::Node& node) {
    ui::Event event;
    event.type = ui::EventType::Click;
    check(ui::dispatch_event_to(node, event), "the generated Click binding dispatched");
}

// Issue #1140 item 1: the synthesized Field (label + `<input name required pattern>`) binds
// exactly like an explicit `<Field>`: the controller seeds the field by name, `required` and the
// glob pattern become rule records, an edit routes through the generated adapter, and a submit
// button click reports/focuses the invalid field and runs `onSubmit` once valid. The page root is
// the library Form itself (the returned element), so the Field host is its first child.
void test_the_native_field_binds_like_an_explicit_field() {
    demo::NativeFieldPage page;
    ui::Node root(8000);
    page.build(root);
    page.mount();
    check(page.form_1().size() == 1, "the synthesized Field seeded one controller field");
    check(page.form_1().find_field("email").has_value(),
          "the native field registered under its input name");
    check(page.form_1().rule_count(page.form_controller_1_id_email_) == 2,
          "required + pattern became two rule records");
    if (root.children().empty()) {
        check(false, "the native page built");
        return;
    }
    ui::Node& form_host = *root.children()[0];
    check(form_host.children().size() == 1, "the Form host rendered its container");
    if (form_host.children().empty()) {
        return;
    }
    ui::Node& form = *form_host.children()[0];
    check(form.children().size() == 2, "the Field host and the submit button ride the Form slot");
    if (form.children().size() != 2) {
        return;
    }
    ui::Node& field_host = *form.children()[0];
    check(field_host.children().size() == 1 && !field_host.children()[0]->children().empty(),
          "the Field rendered its container");
    if (field_host.children().empty() || field_host.children()[0]->children().size() < 4) {
        check(false, "the Field container built");
        return;
    }
    ui::Node& field_view = *field_host.children()[0];
    check_eq(paint_text(*field_view.children()[0]), "Email",
             "the label text reached the synthesized Field");
    ui::Node* widget = field_view.children()[3].get();
    check_eq(widget->element_kind(), "TextInput", "the input itself is the Field's widget");

    // Required fires on an empty submit; the pattern fires on a non-matching edit.
    ui::FocusManager focus;
    focus.set_root(root);
    page.set_form_focus(&focus);
    bool submitted = false;
    page.child_1().prop_onSubmit_ = [&submitted]() { submitted = true; };
    const forms::SubmitResult invalid = page.submit_form_1();
    check(invalid.status == forms::SubmitStatus::Invalid, "an empty native field is invalid");
    check_eq(page.form_controller_1_report_, "email", "submit reports the field by name");
    check(focus.focused() == widget, "submit focused the native field's widget");
    check(!submitted, "an invalid submit does not run onSubmit");

    dispatch_text(*widget, "not-an-email");
    const forms::FieldState* bad = page.form_1().field("email");
    check(bad != nullptr && !bad->issues.empty(), "the pattern rule fired on the edit");
    check_eq(paint_text(*field_view.children()[2]), "Does not match the pattern",
             "the pattern issue repainted through the Field");

    dispatch_text(*widget, "ada@example.com");
    page.form_1().touch(page.form_controller_1_id_email_);
    ui::Node& submit = *form.children()[1];
    check_eq(submit.element_kind(), "Button", "the submit control is a Button");
    click(submit);
    check(page.form_controller_1_last_submit_.status == forms::SubmitStatus::Ok,
          "the valid form submitted through the button");
    check(submitted, "the submit button ran onSubmit");
    check(page.form_controller_1_report_.empty(), "a successful submit clears the report");
    page.unmount();
}

} // namespace

int main() {
    test_the_native_field_binds_like_an_explicit_field();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "native field runtime tests passed\n";
    return 0;
}

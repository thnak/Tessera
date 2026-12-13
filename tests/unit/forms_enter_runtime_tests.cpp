// SPDX-License-Identifier: MIT

// Runtime proof of Enter-to-submit in a generated form (issue #1140 item 2): a plain Enter
// in a form-bound single-line TextInput runs the same submit path as the submit button
// (validate, errors visible, first-invalid focus/report, `onSubmit` on Ok), with the typed
// edit folded in through the generated editor first; Enter in the multiline Field stays the
// line break. Split from forms_codegen_runtime_tests.cpp at the file-size limit.

#include "FormPage.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/forms/form_model.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/text/edit_controller.hpp"

#include <cstddef>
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

// FormPage > View(class `form-page`) > Component host > the library Form's View(class `form`) >
// the caller's Field hosts (slot content).
ui::Node* form_view(ui::Node& root) {
    if (root.children().empty() || root.children()[0]->children().empty()) {
        return nullptr;
    }
    ui::Node& host = *root.children()[0]->children()[0];
    return host.children().empty() ? nullptr : host.children()[0].get();
}

ui::Node* field_host(ui::Node& root, std::size_t index) {
    ui::Node* view = form_view(root);
    if (view == nullptr || view->children().size() <= index) {
        return nullptr;
    }
    return view->children()[index].get();
}

ui::Node* field_part(ui::Node& root, std::size_t index, std::size_t part) {
    ui::Node* host = field_host(root, index);
    if (host == nullptr || host->children().empty() ||
        host->children()[0]->children().size() <= part) {
        return nullptr;
    }
    return host->children()[0]->children()[part].get();
}

ui::Node* field_widget(ui::Node& root, std::size_t index) {
    return field_part(root, index, 3);
}

// #1140 item 2: Enter in a form-bound single-line widget submits the form -- the same path as
// the submit button (validate, errors visible, first-invalid focus/report, `onSubmit` on Ok).
// The editor buffer is the typed value: real key events drive it, and the committed edit the
// editor emits folds into the controller through the generated adapter before the submit runs.
void enter_key(ui::Node& node) {
    ui::Event event;
    event.type = ui::EventType::KeyDown;
    event.key = ui::key::kEnter;
    check(ui::dispatch_event_to(node, event), "the generated KeyDown binding dispatched");
}

void test_enter_in_a_form_field_submits_the_form() {
    demo::FormPage page;
    ui::Node root(8000);
    page.build(root);
    ui::FocusManager focus;
    focus.set_root(root);
    page.set_form_focus(&focus);
    ui::Node* email_widget = field_widget(root, 0);
    check(email_widget != nullptr, "the email widget exists for Enter");
    if (email_widget == nullptr) {
        return;
    }
    bool submitted = false;
    page.child_2().prop_onSubmit_ = [&submitted]() { submitted = true; };

    // Enter on the untouched required field: invalid submit on Enter (report + focus + error),
    // no `onSubmit` -- identical to the submit button's invalid click.
    email_widget->set_pseudo_state(ui::style::PseudoState::Focus, true);
    enter_key(*email_widget);
    check(page.form_controller_2_last_submit_.status == forms::SubmitStatus::Invalid,
          "Enter submitted an untouched form");
    check_eq(page.form_controller_2_report_, "email", "Enter reported the first invalid field");
    check(focus.focused() == email_widget, "Enter focused the first invalid widget");
    check(!submitted, "an invalid Enter submit does not run onSubmit");

    // Type through the editor (real key events), then Enter again: the edit folded into the
    // controller and the settled form submits. The generated adapter is an interaction, so the
    // email field counts as touched; age is touched directly, as the button test does.
    ui::Event commit;
    commit.type = ui::EventType::EditText;
    commit.set_text("ada@example.com");
    check(ui::dispatch_event_to(*email_widget, commit), "the EditText binding dispatched");
    const forms::FieldState* email = page.form_2().field("email");
    check(email != nullptr && email->value.text == "ada@example.com",
          "the typed edit reached the controller through the editor");
    // An edit marks the field dirty, not touched (the model: `touch` is blur/interaction
    // marking); the touched gate needs both fields touched, as in the button test.
    check(email != nullptr && email->dirty, "the editor edit marks the field dirty");
    page.form_2().touch(page.form_controller_2_id_email_);
    page.form_2().touch(page.form_controller_2_id_age_);
    page.form_2().touch(page.form_controller_2_id_bio_);
    enter_key(*email_widget);
    check(page.form_controller_2_last_submit_.status == forms::SubmitStatus::Ok,
          "Enter submitted the settled form");
    check(submitted, "Enter ran onSubmit");

    // The multiline Field (slot index 2): Enter is the line break, never a submit. Dispatching
    // Enter inserts the newline through its editor and leaves the submit state untouched.
    ui::Node* bio_widget = field_widget(root, 2);
    check(bio_widget != nullptr, "the bio widget exists");
    if (bio_widget == nullptr) {
        return;
    }
    const forms::SubmitResult before = page.form_controller_2_last_submit_;
    bio_widget->set_pseudo_state(ui::style::PseudoState::Focus, true);
    enter_key(*bio_widget);
    check(page.form_controller_2_last_submit_.status == before.status,
          "multiline Enter did not submit");
    const forms::FieldState* bio = page.form_2().field("bio");
    check(bio != nullptr && bio->value.text == "\n",
          "multiline Enter inserted the line break into the controller");
}


} // namespace

int main() {
    test_enter_in_a_form_field_submits_the_form();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "forms enter runtime tests passed\n";
    return 0;
}

// SPDX-License-Identifier: MIT

// End-to-end runtime proof of the generated form-state binding (task-103): the compiled `FormPage`
// seeds a `tessera::ui::forms::Form` controller from `initial`, a text edit raised on the generated
// Field widget routes into the controller through the generated `TextChange` adapter, the Field's
// value/error repaint from the controller, submit focuses and reports the first invalid Field, and
// async validation stays on the `CompletionQueue` (submit returns `Pending`, never blocks). No GPU.
//
// The standalone `FieldPage` keeps the pre-`Form` explicit-prop coverage: a scene click drives the
// generated handler and the value prop refresh.

#include "Field.hpp"
#include "FieldPage.hpp"
#include "Form.hpp"
#include "FormPage.hpp"
#include "NativeFieldPage.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/task.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/forms/form_model.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/text/edit_controller.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;
namespace forms = tessera::ui::forms;
namespace runtime = tessera::runtime;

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

// FieldPage > View > [Button, Field host] > the library Field View > [label, value, error, widget].
ui::Node* standalone_field_value(ui::Node& root) {
    if (root.children().empty() || root.children()[0]->children().size() < 2) {
        return nullptr;
    }
    ui::Node& host = *root.children()[0]->children()[1];
    if (host.children().empty() || host.children()[0]->children().size() < 2) {
        return nullptr;
    }
    return host.children()[0]->children()[1].get();
}

void test_the_form_builds_through_the_controller() {
    demo::FormPage page;
    ui::Node root(1000);
    page.build(root);

    check(root.children().size() == 1, "the page builds one root child");
    if (root.children().empty()) {
        return;
    }
    check_eq(root.children()[0]->class_name(), "form-page", "the page root class");
    check(root.children()[0]->children().size() == 1, "the page owns the Form host node");
    if (root.children()[0]->children().empty()) {
        return;
    }
    check_eq(root.children()[0]->children()[0]->element_kind(), "Component",
             "the Form is an ordinary Component host node");
    ui::Node* view = form_view(root);
    check(view != nullptr, "the library Form rendered its container");
    if (view == nullptr) {
        return;
    }
    check_eq(view->class_name(), "form", "the library Form rendered its container");
    check(view->children().size() == 6,
          "all three Fields, the two buttons and the VirtualList ride the Children slot");

    check_eq(paint_text(*field_part(root, 0, 0)), "Email", "the email label reached the Field");
    check_eq(paint_text(*field_part(root, 1, 0)), "Age", "the age label reached the Field");
    check_eq(paint_text(*field_part(root, 0, 1)), "", "the email seed starts empty");
    check_eq(paint_text(*field_part(root, 1, 1)), "0", "the age seed came from `initial`");
    check_eq(paint_text(*field_part(root, 0, 2)), "", "no error before validation");

    // The controller was seeded from `initial` and carries the generated rule records.
    check(page.form_2().size() == 3, "the controller seeded three fields");
    check(page.form_2().find_field("email").has_value(), "the email field is a stable path");
    check(page.form_2().find_field("age").has_value(), "the age field is a stable path");
    check(page.form_2().rule_count(page.form_controller_2_id_email_) == 2,
          "required + minLength became two rule records");
    check(page.form_2().rule_count(page.form_controller_2_id_age_) == 0,
          "a Field without rules adds none");
    check(!page.form_2().can_submit(), "an untouched form is not submittable");
}

void test_an_edit_routes_into_the_controller() {
    demo::FormPage page;
    ui::Node root(2000);
    page.build(root);
    page.mount();
    ui::Node* widget = field_widget(root, 0);
    check(widget != nullptr, "the email widget exists");
    if (widget == nullptr) {
        return;
    }
    check_eq(widget->element_kind(), "TextInput",
             "the Field's slot root is the caller's TextInput");

    dispatch_text(*widget, "ab");

    const forms::FieldState* state = page.form_2().field("email");
    check(state != nullptr, "the controller has the edited field");
    if (state == nullptr) {
        return;
    }
    check_eq(state->value.text, "ab", "the edit reached the controller value");
    check_eq(paint_text(*field_part(root, 0, 1)), "ab",
             "the Field value repainted from the controller");
    check_eq(paint_text(*field_part(root, 0, 2)), "Too short",
             "the Field error repainted from the controller");
    check_eq(page.child_3().prop_value_, "ab", "the generated prop record was refreshed");
    check(page.child_3().prop_errors_.size() == 1 &&
              page.child_3().prop_errors_.front() == "Too short",
          "the Field errors list carries the issue");

    page.unmount();
}

void test_submit_focuses_and_reports_the_first_invalid_field() {
    demo::FormPage page;
    ui::Node root(3000);
    page.build(root);
    ui::FocusManager focus;
    focus.set_root(root);
    page.set_form_focus(&focus);

    ui::Node* email_widget = field_widget(root, 0);
    check(email_widget != nullptr, "the email widget exists for focus");
    if (email_widget == nullptr) {
        return;
    }

    // Submit with an untouched required field: the controller validates, the binding reports the
    // field name and focuses its widget.
    const forms::SubmitResult invalid = page.submit_form_2();
    check(invalid.status == forms::SubmitStatus::Invalid, "an untouched form is invalid");
    check(invalid.first_invalid == page.form_controller_2_id_email_,
          "the first invalid field is the email field");
    check_eq(page.form_controller_2_report_, "email", "submit reports the field by name");
    check(focus.focused() == email_widget, "submit focused the first invalid field's widget");
    check_eq(paint_text(*field_part(root, 0, 2)), "Required",
             "a submit surfaces the first invalid field's error");

    // A valid edit + touch settles the form and routes to the submitted callback.
    dispatch_text(*email_widget, "ada@example.com");
    page.form_2().touch(page.form_controller_2_id_email_);
    page.form_2().touch(page.form_controller_2_id_age_);
    page.form_2().touch(page.form_controller_2_id_bio_);
    bool submitted = false;
    page.child_2().prop_onSubmit_ = [&submitted]() { submitted = true; };
    bool observed_validate = false;
    page.child_2().prop_validate_ = [&observed_validate]() { observed_validate = true; };

    check(page.validate_form_2(), "the settled form validates");
    check(observed_validate, "validate routed to the validate callback prop");
    const forms::SubmitResult ok = page.submit_form_2();
    check(ok.status == forms::SubmitStatus::Ok, "the settled form submits");
    check(submitted, "a successful submit invoked the onSubmit callback prop");
    check(page.form_controller_2_report_.empty(), "a successful submit clears the report");
    check_eq(paint_text(*field_part(root, 0, 2)), "", "a valid field shows no error");
}

void click(ui::Node& node) {
    ui::Event event;
    event.type = ui::EventType::Click;
    check(ui::dispatch_event_to(node, event), "the generated Click binding dispatched");
}

// #1134: `<button type="submit">` clicks the owning Form's submit path (report, focus, callback)
// and `type="reset"` restores the seeded values and hides the issues again.
void test_submit_and_reset_buttons_drive_the_controller() {
    demo::FormPage page;
    ui::Node root(7000);
    page.build(root);
    ui::FocusManager focus;
    focus.set_root(root);
    page.set_form_focus(&focus);
    ui::Node* view = form_view(root);
    check(view != nullptr && view->children().size() == 6, "the form built its buttons");
    if (view == nullptr || view->children().size() != 6) {
        return;
    }
    ui::Node& submit = *view->children()[3];
    ui::Node& reset = *view->children()[4];
    ui::Node* email_widget = field_widget(root, 0);
    check_eq(submit.element_kind(), "Button", "the submit control is a Button");
    bool submitted = false;
    page.child_2().prop_onSubmit_ = [&submitted]() { submitted = true; };

    click(submit);
    check(page.form_controller_2_last_submit_.status == forms::SubmitStatus::Invalid,
          "the submit button submitted an untouched form");
    check_eq(page.form_controller_2_report_, "email", "the submit button reported the first field");
    check(email_widget != nullptr && focus.focused() == email_widget,
          "the submit button focused the first invalid widget");
    check(!submitted, "an invalid submit does not run onSubmit");
    check_eq(paint_text(*field_part(root, 0, 2)), "Required", "the error surfaced");

    check(email_widget != nullptr, "the email widget exists");
    if (email_widget == nullptr) {
        return;
    }
    dispatch_text(*email_widget, "ada@example.com");
    page.form_2().touch(page.form_controller_2_id_email_);
    page.form_2().touch(page.form_controller_2_id_age_);
    page.form_2().touch(page.form_controller_2_id_bio_);
    click(submit);
    check(page.form_controller_2_last_submit_.status == forms::SubmitStatus::Ok,
          "the settled form submitted through the button");
    check(submitted, "the submit button ran onSubmit");

    click(reset);
    const forms::FieldState* email = page.form_2().field("email");
    const forms::FieldState* age = page.form_2().field("age");
    check(email != nullptr && age != nullptr, "the controller kept its fields across a reset");
    if (email == nullptr || age == nullptr) {
        return;
    }
    check_eq(email->value.text, "", "reset restored the email seed");
    check_eq(age->value.text, "0", "reset restored the age seed from `initial`");
    check(!email->dirty && !email->touched, "reset cleared touched/dirty");
    check_eq(paint_text(*field_part(root, 0, 1)), "", "the Field value repainted after reset");
    check_eq(paint_text(*field_part(root, 0, 2)), "", "the surfaced error is hidden after reset");
    check(page.form_controller_2_report_.empty(), "reset clears the submit report");
}

// #1140 item 5: a submit/reset button in a virtual item template runs the one enclosing
// Form's controller. The list is realized through the generated `apply_virtual_11`
// window (host-driven, as in codegen_virtual_runtime); clicking a realized row's button
// dispatches the same `submit_form_2()`/`reset_form_2()` adapter as the Form's direct
// buttons, so the report/focus/callback and the seed restore all land on the single
// controller. The row button is the template's second child (submit first, reset next;
// the realized row root carries them in template order).
void test_template_buttons_drive_the_enclosing_form() {
    demo::FormPage page;
    ui::Node root(8000);
    page.build(root);
    ui::FocusManager focus;
    focus.set_root(root);
    page.set_form_focus(&focus);
    ui::Node* view = form_view(root);
    check(view != nullptr && view->children().size() == 6, "the form built its virtual list");
    if (view == nullptr || view->children().size() != 6) {
        return;
    }
    ui::Node& list = *view->children()[5];
    check_eq(list.element_kind(), "VirtualList", "the template host is the VirtualList");
    check(list.children().empty(), "no row is realized before the host applies a window");

    // Realize both rows ([0, 2) over state::items = {"a", "b"}).
    page.apply_virtual_11(0, 2);
    check(list.children().size() == 2, "both rows realized");
    if (list.children().size() != 2) {
        return;
    }
    ui::Node& row_submit = *list.children()[0]->children()[0];
    ui::Node& row_reset = *list.children()[1]->children()[1];
    check_eq(row_submit.element_kind(), "Button", "the row submit control is a Button");
    check_eq(paint_text(row_submit), "RowSave", "the row submit button carries its label");
    check_eq(paint_text(row_reset), "RowReset", "the row reset button carries its label");

    bool submitted = false;
    page.child_2().prop_onSubmit_ = [&submitted]() { submitted = true; };

    // A click on row 0's submit submits the (untouched, invalid) enclosing form.
    click(row_submit);
    check(page.form_controller_2_last_submit_.status == forms::SubmitStatus::Invalid,
          "the row submit button submitted the enclosing form");
    check_eq(page.form_controller_2_report_, "email",
             "the row submit reported the first invalid field");
    ui::Node* email_widget = field_widget(root, 0);
    check(email_widget != nullptr && focus.focused() == email_widget,
          "the row submit focused the first invalid widget");
    check(!submitted, "an invalid row submit does not run onSubmit");

    // Settle the form and submit from row 1's button: the same controller answers.
    check(email_widget != nullptr, "the email widget exists");
    if (email_widget == nullptr) {
        return;
    }
    dispatch_text(*email_widget, "ada@example.com");
    page.form_2().touch(page.form_controller_2_id_email_);
    page.form_2().touch(page.form_controller_2_id_age_);
    page.form_2().touch(page.form_controller_2_id_bio_);
    click(*list.children()[1]->children()[0]);
    check(page.form_controller_2_last_submit_.status == forms::SubmitStatus::Ok,
          "the second row's submit button submitted the settled form");
    check(submitted, "the row submit ran onSubmit");

    // Row 1's reset restores the seeds on the same single controller.
    click(row_reset);
    const forms::FieldState* email = page.form_2().field("email");
    const forms::FieldState* age = page.form_2().field("age");
    check(email != nullptr && age != nullptr, "the controller kept its fields across a row reset");
    if (email == nullptr || age == nullptr) {
        return;
    }
    check_eq(email->value.text, "", "the row reset restored the email seed");
    check_eq(age->value.text, "0", "the row reset restored the age seed from `initial`");
    check(!email->dirty && !email->touched, "the row reset cleared touched/dirty");
    check(page.form_controller_2_report_.empty(), "the row reset clears the submit report");
}

runtime::Task<bool> not_taken(runtime::TaskContext, const forms::FormValue& value) {
    co_return value.text != "taken";
}

void test_async_validation_stays_on_the_completion_queue() {
    runtime::CompletionQueue queue(8);
    demo::FormPage page;
    page.form_controller_2_config_.completion_queue = &queue;
    ui::Node root(4000);
    page.build(root);

    check(page.form_2().set_async_validator(page.form_controller_2_id_email_, &not_taken),
          "an async validator attaches to the seeded controller");
    ui::Node* async_widget = field_widget(root, 0);
    check(async_widget != nullptr, "the async widget exists");
    if (async_widget == nullptr) {
        return;
    }
    dispatch_text(*async_widget, "taken");
    check(page.form_2().touch(page.form_controller_2_id_email_),
          "touch schedules async validation");
    const forms::FieldState* pending = page.form_2().field("email");
    check(pending != nullptr && pending->state == forms::ValidationState::Pending,
          "the field is Pending while the validator is in flight");
    check(queue.size() > 0, "the async bridge is queued, not run inline");

    // Submit returns immediately with Pending: no UI-thread wait for the validator.
    const forms::SubmitResult in_flight = page.submit_form_2();
    check(in_flight.status == forms::SubmitStatus::Pending,
          "submit reports Pending without blocking");
    check(in_flight.pending == 1, "the pending field count is reported");

    queue.run(8);
    page.apply_state();
    const forms::SubmitResult settled = page.submit_form_2();
    check(settled.status == forms::SubmitStatus::Invalid,
          "the settled async rejection blocks submit");
    check_eq(page.form_controller_2_report_, "email", "the rejected field is reported");
    check_eq(paint_text(*field_part(root, 0, 2)), "Invalid",
             "the async issue repainted through the controller");
}

void test_the_standalone_field_still_uses_explicit_props() {
    demo::FieldPage page;
    ui::Node root(5000);
    ui::UpdateScheduler scheduler;
    page.build(root);
    page.mount();
    page.attach_scheduler(scheduler);
    if (root.children().empty() || root.children()[0]->children().size() < 2) {
        check(false, "the standalone Field page built");
        return;
    }
    ui::Node& form = *root.children()[0];
    ui::Node* value = standalone_field_value(root);
    check(value != nullptr, "the standalone Field value text exists");
    if (value == nullptr) {
        return;
    }
    ui::Event click;
    click.type = ui::EventType::Click;
    check(ui::dispatch_event_to(*form.children()[0], click), "the Button binding dispatched");
    page.update();
    scheduler.flush(); // the Field runs from its own ticket, scheduled by the page (ADR-056)
    check_eq(paint_text(*value), "ada@example.com",
             "the state change reached the Field through apply_props()/apply_state()");
    page.detach_scheduler(scheduler);
    page.unmount();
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

void test_the_build_is_deterministic() {
    const auto snapshot = [](ui::Node& root) {
        std::string out;
        for (const auto& child : root.children()) {
            out +=
                std::string(child->element_kind()) + ":" + std::string(child->class_name()) + ";";
        }
        return out;
    };
    demo::FormPage first;
    ui::Node first_root(6000);
    first.build(first_root);
    demo::FormPage second;
    ui::Node second_root(6000);
    second.build(second_root);
    check_eq(snapshot(first_root), snapshot(second_root), "two builds produce the same tree");
}

} // namespace

int main() {
    test_the_form_builds_through_the_controller();
    test_an_edit_routes_into_the_controller();
    test_submit_focuses_and_reports_the_first_invalid_field();
    test_async_validation_stays_on_the_completion_queue();
    test_submit_and_reset_buttons_drive_the_controller();
    test_template_buttons_drive_the_enclosing_form();
    test_the_standalone_field_still_uses_explicit_props();
    test_the_native_field_binds_like_an_explicit_field();
    test_the_build_is_deterministic();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "forms codegen runtime tests passed\n";
    return 0;
}

// SPDX-License-Identifier: MIT
//
// The preview session's library-Form actions (issue #1140 item 4; `scene_form.hpp` states the
// model, `scene_session_form.cpp` seeds and binds the controllers): running a `form::submit` /
// `form::reset` click over the session's real `tessera::ui::forms::Form` controller - the
// generated `submit_form_N`/`reset_form_N` paths (errors visible, submit/reset, first-invalid
// report and focus, the `onSubmit` callback on Ok) - plus the refresh that copies controller
// state into the Field callee's `prop::value`/`prop::error`/`prop::errors` cells and the fold
// of committed widget edits back into the controllers (the generated edit adapter's `set_value`).

#include "scene_build.hpp"
#include "scene_session.hpp"
#include "scene_session_slots.hpp"
#include "tessera/ui/scene/focus.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::cli {

namespace forms = tessera::ui::forms;
namespace ui = tessera::ui;

namespace {

void focus_first_focusable(ui::FocusManager& focus, ui::Node* node) {
    ui::Node* current = node;
    while (current != nullptr && !current->focusable()) {
        if (current->children().empty()) {
            current = nullptr;
            break;
        }
        current = current->children().front().get();
    }
    if (current != nullptr) {
        (void)focus.request_focus(current);
    }
}

} // namespace

bool PreviewSession::run_form_callback(const std::string& handler_id, std::size_t frame,
                                       const std::string* value) {
    if (handler_id.empty()) {
        return true; // an absent callback prop is a no-op, as in generated code
    }
    const std::vector<ir::Param>* params = nullptr;
    const std::vector<ir::Action>* actions = nullptr;
    if (!resolve_body(module_, *frames_[frame].component, handler_id, params, actions)) {
        unrun_.push_back(handler_id);
        return false;
    }
    const bool takes_payload = params != nullptr && !params->empty();
    if (takes_payload && (value == nullptr || params->front().type != "TextChangeEvent")) {
        // `onSubmit`/`validate` are payload-free (`() => void`); a body that declares a
        // parameter needs a record this evaluator cannot build -- reported, like a
        // payload-taking click handler.
        unrun_.push_back(handler_id);
        return false;
    }
    if (actions->empty()) {
        return true;
    }
    // Copy-on-success, as for scene handlers: a refused callback leaves no partial writes.
    eval::Scope* const scope = frames_[frame].scope;
    eval::Scope with_params = *scope;
    if (takes_payload) {
        eval::Record target;
        target.type = "TextTarget";
        target.fields.push_back({"value", eval::Value::of_string(*value)});
        eval::Record record;
        record.type = "TextChangeEvent";
        record.fields.push_back({"value", eval::Value::of_string(*value)});
        record.fields.push_back({"target", eval::Value::of_record(std::move(target))});
        with_params[params->front().name] = eval::Value::of_record(std::move(record));
    }
    if (!run_actions(frame, *actions, &with_params)) {
        unrun_.push_back(handler_id);
        return false;
    }
    for (auto& [name, cell] : *scope) {
        if (const auto found = with_params.find(name); found != with_params.end()) {
            cell = std::move(found->second);
        }
    }
    dirty_ = true;
    if (pending_) {
        pending_->after_handler();
    }
    return true;
}

namespace {

// The cells a Field paints are strings and lists of strings; `eval::Value` has no `==`.
bool same_cell(const eval::Value& left, const eval::Value& right) {
    const std::string* text = left.as_string();
    if (text != nullptr) {
        return right.as_string() != nullptr && *text == *right.as_string();
    }
    const eval::List* first = left.as_list();
    const eval::List* second = right.as_list();
    return first != nullptr && second != nullptr && first->size() == second->size() &&
           std::equal(first->begin(), first->end(), second->begin(), same_cell);
}

} // namespace

void PreviewSession::apply_form_fields(std::size_t form_index) {
    if (form_index >= form_states_.size()) {
        return;
    }
    PreviewFormState& state = *form_states_[form_index];
    if (!state.controller) {
        return;
    }
    forms::Form& controller = *state.controller;
    for (std::size_t index = 0; index < state.binding.fields.size(); ++index) {
        const SceneFormField& field = state.binding.fields[index];
        const forms::FieldState* field_state = controller.field(field.name);
        if (field_state == nullptr) {
            continue;
        }
        // The Field callee frame of this build, filled by `attach_forms`; a frame without a
        // scope (a stale index) paints nothing.
        std::size_t callee_frame = field.frame;
        if (index < state.field_frames.size()) {
            callee_frame = state.field_frames[index];
        }
        if (callee_frame >= frames_.size() || frames_[callee_frame].scope == nullptr) {
            continue;
        }
        eval::Scope& callee_scope = *frames_[callee_frame].scope;
        const bool show_errors = field_state->touched || field_state->dirty || state.errors_visible;
        std::string first_error;
        std::vector<std::string> errors;
        if (show_errors) {
            for (const forms::FormIssue& issue : field_state->issues) {
                if (!errors.empty() || issue.severity == forms::IssueSeverity::Error) {
                    errors.push_back(issue.message);
                }
                if (first_error.empty() && issue.severity == forms::IssueSeverity::Error) {
                    first_error = issue.message;
                }
            }
        }
        // The Field status lines read `prop::value`/`prop::error`/`prop::errors` in the callee
        // scope, so the refresh writes those cells; the next rebuild paints them. Only a cell
        // the callee declares exists there -- a hand-built Field without the prop keeps the
        // build's own evaluation, exactly as `apply_props` would not invent it.
        eval::Scope& painted = form_cells_[frames_[callee_frame].key];
        const auto write = [&](const std::string& cell, eval::Value value) {
            const auto found = callee_scope.find(cell);
            if (found == callee_scope.end()) {
                return;
            }
            found->second = value;
            const auto [last, inserted] = painted.try_emplace(cell, value);
            if (inserted || !same_cell(last->second, value)) {
                last->second = std::move(value);
                state.stale = true; // the tree was painted before the controller said this
            }
        };
        // A secure widget's value is never handed to the Field, which would show it (ADR-164).
        const ui::Node* const widget =
            field.widget != 0 ? node_by_automation_id(field.widget) : nullptr;
        write("prop::value", eval::Value::of_string(widget != nullptr && widget->secret_text()
                                                        ? std::string()
                                                        : field_state->value.text));
        write("prop::error", eval::Value::of_string(first_error));
        eval::List error_list;
        error_list.reserve(errors.size());
        for (const std::string& error : errors) {
            error_list.push_back(eval::Value::of_string(error));
        }
        write("prop::errors", eval::Value::of_list(std::move(error_list)));
    }
}

bool PreviewSession::run_form_action(const std::string& action, std::size_t form_index,
                                     std::size_t frame) {
    if (form_index >= form_states_.size()) {
        return false;
    }
    form_index = PreviewFieldArrays::owner_of(form_states_, form_index); // Enter in a row
    PreviewFormState& state = *form_states_[form_index];
    if (!state.controller) {
        return false; // reported unrun by the caller, with the slot's reason
    }
    forms::Form& controller = *state.controller;
    bool ran = true;
    if (action == "form::submit") {
        state.errors_visible = true;
        forms::SubmitResult result = controller.submit();
        const std::vector<std::size_t> rows = PreviewFieldArrays::rows_of(form_states_, form_index);
        for (const std::size_t row : rows) {
            form_states_[row]->errors_visible = true;
            if (!form_states_[row]->controller->validate_all(false) &&
                result.status == forms::SubmitStatus::Ok) {
                result.status = forms::SubmitStatus::Invalid;
            }
        }
        state.last_submit = result;
        state.report.clear();
        if (result.status == forms::SubmitStatus::Ok) {
            field_arrays_.fill_data(form_states_, form_index, frames_, false);
            ran = run_form_callback(state.binding.on_submit, state.binding.frame);
            field_arrays_.fill_data(form_states_, form_index, frames_, true);
        } else if (result.status == forms::SubmitStatus::Invalid) {
            // Report the first invalid field by name and focus its widget, as
            // `submit_form_N` does.
            for (const SceneFormField& field : state.binding.fields) {
                const forms::FieldState* field_state = controller.field(field.name);
                if (field_state != nullptr && field_state->id == result.first_invalid) {
                    state.report = field.name;
                    if (field.widget != 0) {
                        if (ui::Node* widget = node_by_automation_id(field.widget)) {
                            ui::FocusManager& focus = router_.focus_manager();
                            focus.set_root(*root_);
                            focus_first_focusable(focus, widget);
                        }
                    }
                    break;
                }
            }
            // No own field failed: the first invalid row field.
            for (const std::size_t row : rows) {
                if (!state.report.empty()) {
                    break;
                }
                for (const SceneFormField& field : form_states_[row]->binding.fields) {
                    const forms::FieldState* field_state =
                        form_states_[row]->controller->field(field.name);
                    ui::Node* const widget =
                        field.widget != 0 ? node_by_automation_id(field.widget) : nullptr;
                    if (field_state != nullptr && field_state->blocking() && widget != nullptr) {
                        state.report = field.name;
                        ui::FocusManager& focus = router_.focus_manager();
                        focus.set_root(*root_);
                        focus_first_focusable(focus, widget);
                        break;
                    }
                }
            }
        }
        for (const std::size_t row : rows) {
            apply_form_fields(row);
        }
        ++state.submit_count;
        state.submitted = true;
        apply_form_fields(form_index);
        ran_.push_back(action);
        dirty_ = true;
        if (pending_) {
            pending_->after_handler();
        }
        return ran;
    }
    if (action == "form::reset") {
        reset_form_state(form_index);
        ran_.push_back(action);
        dirty_ = true;
        if (pending_) {
            pending_->after_handler();
        }
        return true;
    }
    (void)frame;
    return false;
}

void PreviewSession::track_form_focus() {
    for (auto& state_ptr : form_states_) {
        PreviewFormState& state = *state_ptr;
        if (!state.controller) {
            continue;
        }
        std::string focused;
        for (const SceneFormField& field : state.binding.fields) {
            const ui::Node* const widget =
                field.widget != 0 ? node_by_automation_id(field.widget) : nullptr;
            if (widget != nullptr &&
                (ui::style::has_state(widget->pseudo_state(), ui::style::PseudoState::Focus) ||
                 ui::style::has_state(widget->pseudo_state(),
                                      ui::style::PseudoState::FocusWithin))) {
                focused = field.name;
                break;
            }
        }
        if (focused == state.focused_field) {
            continue;
        }
        if (const auto id = state.controller->find_field(state.focused_field)) {
            (void)state.controller->touch(*id);
        }
        state.focused_field = std::move(focused);
    }
}

// The generated edit adapter's `set_value`, run after `attach_text_fields()`: each form-bound
// widget's buffer is the typed value, so it lands in the controller (which re-validates the
// field) and the Field cells refresh from the controller. A widget the session attached this
// build carries the edit controller's buffer; a fresh form was just seeded from `initial`, so
// the fold only adds what the user typed (or what an earlier build carried).
void PreviewSession::sync_form_fields() {
    for (auto& state_ptr : form_states_) {
        PreviewFormState& state = *state_ptr;
        if (!state.controller) {
            continue;
        }
        forms::Form& controller = *state.controller;
        for (const SceneFormField& field : state.binding.fields) {
            if (field.widget == 0) {
                continue;
            }
            for (const auto& text_field : text_fields_) {
                if (text_field != nullptr && text_field->automation_id == field.widget) {
                    const auto id = controller.find_field(field.name);
                    if (id) {
                        const forms::FieldState* current = controller.field(*id);
                        const std::string buffer(text_field->editor.buffer().text());
                        if (current == nullptr || current->value.text != buffer) {
                            (void)controller.set_value(*id, forms::FormValue::from_string(buffer));
                        }
                    }
                    break;
                }
            }
        }
    }
    for (std::size_t form_index = 0; form_index < form_states_.size(); ++form_index) {
        drive_form(form_index);
    }
}
} // namespace tessera::compiler::codegen::cli

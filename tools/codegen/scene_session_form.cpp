// SPDX-License-Identifier: MIT
//
// The preview session's library-Form binding (issue #1140 item 4; `scene_form.hpp` states the
// model). Codegen resolves a `form::submit`/`form::reset` button click to the enclosing Form's
// generated `submit_form_N()`/`reset_form_N()`; the preview runs the same two paths here over a
// real `tessera::ui::forms::Form` controller:
//
//   * attach: seed each form from its literal `initial` list and its Fields' `required`/
//     `validators` rules (the generated `seed_form_N`), bind each `form::` button to a scene
//     click slot, and -- because the edit controller owns the typed text across a rebuild --
//     sync each widget's buffer into its controller field (the generated `TextChange` adapter's
//     `set_value`);
//   * submit: `errors_visible`, `submit()`, the first-invalid report and focus, the `onSubmit`
//     callback on `Ok` (the generated `submit_form_N`);
//   * reset: `reset()`, pristine errors/report, refresh (the generated `reset_form_N`);
//   * refresh: the controller -> Field `value`/`error`/`errors` copy into the Field callee's
//     `prop::` cells (the generated `apply_form_fields_N`), so the status lines paint what the
//     controller holds and the next rebuild shows it.
//
// Markup a build cannot model (an unknown validator string, a rule past the model's caps) keeps
// its slot unrun with a named reason: the click is reported, never silently a no-op.

#include "scene_build.hpp"
#include "scene_session.hpp"
#include "scene_session_slots.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli {
namespace {

namespace forms = tessera::ui::forms;
namespace ui = tessera::ui;

// Codegen's rule cap (`form_binding_rules.cpp`): a binding past it is rejected there, and here
// it keeps its buttons unrun rather than silently truncating.
constexpr std::size_t kMaxGeneratedRules = 8;

std::optional<std::int64_t> signed_int(std::string_view text) {
    std::int64_t value = 0;
    const char* begin = text.data();
    const auto parsed = std::from_chars(begin, begin + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != begin + text.size()) {
        return std::nullopt;
    }
    return value;
}

std::optional<std::int64_t> non_negative_int(std::string_view text) {
    std::int64_t value = 0;
    const char* begin = text.data();
    const auto parsed = std::from_chars(begin, begin + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != begin + text.size() || value < 0) {
        return std::nullopt;
    }
    return value;
}

// One parsed `validators` entry plus the modifiers that follow it, mirroring codegen's
// `parse_field_rules`: `optional` (whole-field, empty skips every rule except `required`),
// `code:`/`message:` (apply to the rule before them) and the rule strings themselves.
struct ParsedRule {
    forms::SyncRule rule;
    bool is_required = false;
};

// Parses one Field's `required` flag and `validators` strings into model rules. False -- with
// `why` naming the entry -- for anything codegen would reject, so the caller keeps the form's
// buttons unrun instead of seeding a guessed binding. `equal_to` resolves against the form's
// fields by name through `field_id`.
bool parse_rules(const SceneFormField& field, const std::vector<SceneFormBinding>& forms_seeds,
                 const std::vector<std::string>& field_names,
                 const std::vector<forms::FieldId>& field_ids, std::vector<forms::SyncRule>& out,
                 std::string& why) {
    (void)forms_seeds;
    std::vector<ParsedRule> parsed;
    const auto add = [&](forms::SyncRule rule, bool required) {
        if (required) {
            for (const ParsedRule& existing : parsed) {
                if (existing.is_required) {
                    return true; // deduped, as codegen's `add_rule`
                }
            }
        }
        parsed.push_back({std::move(rule), required});
        return parsed.size() <= kMaxGeneratedRules;
    };
    if (field.required) {
        forms::SyncRule rule;
        rule.kind = forms::RuleKind::Required;
        if (!add(std::move(rule), true)) {
            why = "the form-bound Field `" + field.name + "` has more than " +
                  std::to_string(kMaxGeneratedRules) + " rules";
            return false;
        }
    }
    bool optional_field = false;
    for (const std::string& text : field.validators) {
        if (text == "optional") {
            for (ParsedRule& existing : parsed) {
                existing.rule.skip_empty = existing.rule.kind != forms::RuleKind::Required;
            }
            optional_field = true;
            continue;
        }
        if (text.rfind("message:", 0) == 0 || text.rfind("code:", 0) == 0) {
            if (parsed.empty()) {
                why = "the form-bound Field `" + field.name + "`: `" + text +
                      "` has no rule before it to modify";
                return false;
            }
            const bool is_message = text.front() == 'm';
            (is_message ? parsed.back().rule.message : parsed.back().rule.code) =
                text.substr(is_message ? 8 : 5);
            continue;
        }
        forms::SyncRule rule;
        bool required = false;
        if (text == "required") {
            rule.kind = forms::RuleKind::Required;
            required = true;
        } else if (text.rfind("minLength:", 0) == 0) {
            const auto bound = non_negative_int(std::string_view(text).substr(10));
            if (!bound) {
                why = "`" + text + "` needs a non-negative integer bound";
                return false;
            }
            rule.kind = forms::RuleKind::MinLength;
            rule.minimum = *bound;
        } else if (text.rfind("maxLength:", 0) == 0) {
            const auto bound = non_negative_int(std::string_view(text).substr(10));
            if (!bound) {
                why = "`" + text + "` needs a non-negative integer bound";
                return false;
            }
            rule.kind = forms::RuleKind::MaxLength;
            rule.maximum = *bound;
        } else if (text.rfind("numMin:", 0) == 0 || text.rfind("numMax:", 0) == 0) {
            const bool low = text[3] == 'M' && text[4] == 'i';
            const auto bound = signed_int(std::string_view(text).substr(7));
            if (!bound) {
                why = "`" + text + "` needs an integer bound";
                return false;
            }
            rule.kind = forms::RuleKind::NumericRange;
            rule.minimum = low ? *bound : std::numeric_limits<std::int64_t>::min();
            rule.maximum = low ? std::numeric_limits<std::int64_t>::max() : *bound;
        } else if (text.rfind("oneOf:", 0) == 0) {
            std::string_view rest = std::string_view(text).substr(6);
            while (!rest.empty()) {
                const std::size_t bar = rest.find('|');
                rule.options.emplace_back(rest.substr(0, bar));
                rest = bar == std::string_view::npos ? std::string_view() : rest.substr(bar + 1);
            }
            if (rule.options.empty() || rule.options.size() > 32) {
                why = "`oneOf:` needs 1 to 32 values separated by `|`";
                return false;
            }
            rule.kind = forms::RuleKind::OneOf;
        } else if (text.rfind("equalTo:", 0) == 0) {
            if (text.size() == 8) {
                why = "`equalTo:` needs a field name";
                return false;
            }
            const std::string target = text.substr(8);
            bool known = false;
            for (std::size_t index = 0; index < field_names.size(); ++index) {
                if (field_names[index] == target) {
                    rule.equal_to = field_ids[index];
                    known = true;
                    break;
                }
            }
            if (!known) {
                why = "the form-bound Field `" + field.name + "` is `equalTo:" + target +
                      "`, but no Field of that name is in the Form";
                return false;
            }
            rule.kind = forms::RuleKind::EqualTo;
        } else if (text.rfind("pattern:", 0) == 0) {
            if (text.size() == 8) {
                why = "`pattern:` needs a glob after the colon";
                return false;
            }
            rule.kind = forms::RuleKind::Pattern;
            rule.pattern = text.substr(8);
        } else {
            why = "`" + text +
                  "` is not a supported rule (required, minLength:N, maxLength:N, "
                  "pattern:GLOB, numMin:N, numMax:N, oneOf:A|B, equalTo:FIELD, plus the "
                  "modifiers optional, code:TEXT, message:TEXT)";
            return false;
        }
        rule.skip_empty = optional_field && rule.kind != forms::RuleKind::Required;
        if (!add(std::move(rule), required)) {
            why = "the form-bound Field `" + field.name + "` has more than " +
                  std::to_string(kMaxGeneratedRules) + " rules";
            return false;
        }
    }
    out.reserve(parsed.size());
    for (ParsedRule& entry : parsed) {
        out.push_back(std::move(entry.rule));
    }
    return true;
}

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

bool PreviewSession::run_form_callback(const std::string& handler_id, std::size_t frame) {
    if (handler_id.empty()) {
        return true; // an absent callback prop is a no-op, as in generated code
    }
    const std::vector<ir::Param>* params = nullptr;
    const std::vector<ir::Action>* actions = nullptr;
    if (!resolve_body(module_, *frames_[frame].component, handler_id, params, actions)) {
        unrun_.push_back(handler_id);
        return false;
    }
    if (params != nullptr && !params->empty()) {
        // `onSubmit`/`validate` are payload-free (`() => void`); a body that declares a
        // parameter needs a record this evaluator cannot build -- reported, like a
        // payload-taking click handler.
        unrun_.push_back(handler_id);
        return false;
    }
    if (actions->empty()) {
        return true;
    }
    if (!run_actions(frame, *actions)) {
        unrun_.push_back(handler_id);
        return false;
    }
    dirty_ = true;
    if (pending_) {
        pending_->after_handler();
    }
    return true;
}

void PreviewSession::apply_form_fields(std::size_t form_index) {
    if (form_index >= form_states_.size()) {
        return;
    }
    FormState& state = *form_states_[form_index];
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
        const auto write = [&callee_scope](const std::string& cell, eval::Value value) {
            const auto found = callee_scope.find(cell);
            if (found != callee_scope.end()) {
                found->second = std::move(value);
            }
        };
        write("prop::value", eval::Value::of_string(field_state->value.text));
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
    FormState& state = *form_states_[form_index];
    if (!state.controller) {
        return false; // reported unrun by the caller, with the slot's reason
    }
    forms::Form& controller = *state.controller;
    bool ran = true;
    if (action == "form::submit") {
        state.errors_visible = true;
        const forms::SubmitResult result = controller.submit();
        state.last_submit = result;
        state.report.clear();
        if (result.status == forms::SubmitStatus::Ok) {
            ran = run_form_callback(state.binding.on_submit, state.binding.frame);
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
        }
        apply_form_fields(form_index);
        ran_.push_back(action);
        dirty_ = true;
        if (pending_) {
            pending_->after_handler();
        }
        return ran;
    }
    if (action == "form::reset") {
        controller.reset();
        state.errors_visible = false;
        state.last_submit = {};
        state.report.clear();
        apply_form_fields(form_index);
        // The widget buffers take the seeded values back now (`reset_form_N` repaints every
        // Field); the rebuild this dirty flag owes re-seeds them from the refreshed cells.
        for (const SceneFormField& field : state.binding.fields) {
            if (field.widget == 0) {
                continue;
            }
            const forms::FieldState* field_state = controller.field(field.name);
            if (field_state == nullptr) {
                continue;
            }
            for (const auto& text_field : text_fields_) {
                if (text_field != nullptr && text_field->automation_id == field.widget) {
                    text_field->editor.set_text(field_state->value.text);
                    break;
                }
            }
        }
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

void PreviewSession::attach_forms(const SceneBuildResult& built) {
    form_bindings_ = built.forms;
    // One state per binding of this build. A controller whose Form instance node id matches a
    // surviving state keeps its values (typed text, touched, errors_visible) across the
    // rebuild; a fresh form seeds below.
    std::vector<std::unique_ptr<FormState>> next;
    next.reserve(built.forms.size());
    for (const SceneFormBinding& binding : built.forms) {
        auto state = std::make_unique<FormState>();
        state->binding = binding;
        for (auto& old : form_states_) {
            if (old->binding.node_id == binding.node_id) {
                // The state itself survives the rebuild (its controller with it); only the
                // binding snapshot and the per-build field frames are refreshed below.
                state = std::move(old);
                break;
            }
        }
        next.push_back(std::move(state));
    }
    form_states_ = std::move(next);

    // Seed the fresh controllers and attach their rules. A form whose seeds or rules the
    // collection cannot model keeps no controller: its buttons stay unrun (named below).
    std::vector<std::string> unmodeled(built.forms.size());
    for (std::size_t form_index = 0; form_index < form_states_.size(); ++form_index) {
        FormState& state = *form_states_[form_index];
        if (state.controller) {
            continue; // seeded by an earlier build of this session
        }
        const SceneFormBinding& binding = state.binding;
        forms::FormConfig config;
        if (binding.validate_on_submit) {
            config.require_touched_for_submit = false;
        }
        // The controller is constructed in place in the state (the model is move-only and
        // `optional<Form>` has no move assignment to fill from a local), then seeded.
        state.controller.emplace(config);
        forms::Form& controller = *state.controller;
        std::vector<std::string> names;
        std::vector<forms::FieldId> ids;
        std::string why;
        bool duplicate = false;
        for (const auto& [name, value] : binding.seeds) {
            if (const auto found = controller.find_field(name)) {
                (void)found;
                duplicate = true;
                break;
            }
            const auto id = controller.add_field(name, forms::FormValue::from_string(value));
            if (!id) {
                duplicate = true;
                break;
            }
            names.push_back(name);
            ids.push_back(*id);
        }
        if (duplicate) {
            why = "a duplicate `initial` seed in the Form `" + binding.node_id + "`";
        }
        // A Field declared in the tree exists even when `initial` omits it.
        if (why.empty()) {
            for (const SceneFormField& field : binding.fields) {
                if (controller.find_field(field.name)) {
                    continue;
                }
                const auto id =
                    controller.add_field(field.name, forms::FormValue::from_string(std::string()));
                if (!id) {
                    why = "field `" + field.name + "` could not be added to the Form `" +
                          binding.node_id + "`";
                    break;
                }
            }
        }
        if (why.empty()) {
            // Field ids in declaration order (seeds may interleave): resolve by name.
            names.clear();
            ids.clear();
            for (const SceneFormField& field : binding.fields) {
                names.push_back(field.name);
                ids.push_back(controller.find_field(field.name).value_or(forms::kInvalidFieldId));
            }
            for (const SceneFormField& field : binding.fields) {
                std::vector<forms::SyncRule> rules;
                if (!parse_rules(field, built.forms, names, ids, rules, why)) {
                    break;
                }
                const forms::FieldId id =
                    controller.find_field(field.name).value_or(forms::kInvalidFieldId);
                for (forms::SyncRule& rule : rules) {
                    (void)controller.add_rule(id, std::move(rule));
                }
            }
        }
        if (!why.empty()) {
            unmodeled[form_index] = why;
            state.controller.reset(); // an unmodeled form keeps no controller (named below)
            continue;
        }
    }

    // The Field callee frames of this build: the walk records each Field's frame as the
    // scope it was built in; the callee instance frame is the frame whose component is the
    // Field and whose parent is the Field's frame. Resolved per build so a refresh writes
    // the scope the status lines read now.
    for (auto& state_ptr : form_states_) {
        FormState& state = *state_ptr;
        state.field_frames.assign(state.binding.fields.size(), static_cast<std::size_t>(-1));
        for (std::size_t index = 0; index < state.binding.fields.size(); ++index) {
            const SceneFormField& field = state.binding.fields[index];
            for (std::size_t frame_index = 0; frame_index < frames_.size(); ++frame_index) {
                const SceneInstanceFrame& frame = frames_[frame_index];
                if (frame.parent == field.frame && frame.component != nullptr &&
                    frame.component->name == "Field") {
                    state.field_frames[index] = frame_index;
                    break;
                }
            }
            if (state.field_frames[index] == static_cast<std::size_t>(-1)) {
                // No callee instance (a hand-built Field slot): the owning frame's scope is
                // where the walk evaluated the Field's props.
                state.field_frames[index] = field.frame;
            }
        }
    }

    // Refresh every Field's cells from its controller. The widget buffers are folded in by
    // `sync_form_fields()` after `attach_text_fields()`, because the edit controllers are
    // (re)attached there and a rebuild's own attach precedes the fold.
    for (std::size_t form_index = 0; form_index < form_states_.size(); ++form_index) {
        apply_form_fields(form_index);
    }

    // Bind each `form::` button to a scene click slot, exactly as `bind_handler` binds a
    // handler: the callback marks the slot reached and the post-dispatch pass runs the
    // action. An unmodeled form's buttons keep a named reason and stay unrun.
    for (const SceneFormButton& button : built.form_buttons) {
        auto slot = std::make_unique<HandlerSlot>();
        slot->handler_id = button.action;
        slot->frame = button.frame;
        slot->form_action = button.action;
        slot->form_index = button.form;
        if (button.form >= form_states_.size() || !form_states_[button.form]->controller) {
            slot->reason =
                unmodeled[button.form].empty()
                    ? "the enclosing Form (`" + built.forms[button.form].node_id +
                          "`) has no controller in this preview"
                    : "the enclosing Form could not be modeled: " + unmodeled[button.form];
            slot->can_run = false;
        } else {
            slot->can_run = true;
        }
        HandlerSlot* const raw = slot.get();
        slots_.push_back(std::move(slot));
        if (ui::Node* node = node_by_automation_id(button.automation_id)) {
            static ui::EventType click = ui::EventType::Click;
            (void)node->bind_event(click, &PreviewSession::on_scene_event, raw);
        }
    }
}

// The generated edit adapter's `set_value`, run after `attach_text_fields()`: each form-bound
// widget's buffer is the typed value, so it lands in the controller (which re-validates the
// field) and the Field cells refresh from the controller. A widget the session attached this
// build carries the edit controller's buffer; a fresh form was just seeded from `initial`, so
// the fold only adds what the user typed (or what an earlier build carried).
void PreviewSession::sync_form_fields() {
    for (auto& state_ptr : form_states_) {
        FormState& state = *state_ptr;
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
                            // A committed edit is an interaction: the field is touched, which
                            // is what lets a later submit pass the touched gate (the generated
                            // adapter's edit is likewise a user interaction, not a seed).
                            (void)controller.touch(*id);
                        }
                    }
                    break;
                }
            }
        }
    }
    for (std::size_t form_index = 0; form_index < form_states_.size(); ++form_index) {
        apply_form_fields(form_index);
    }
}

} // namespace tessera::compiler::codegen::cli

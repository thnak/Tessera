// SPDX-License-Identifier: MIT
//
// The part of the generated form binding that reacts to component state (docs/specs/
// forms-bridge-v1.md section 10.4; codegen's emit_form_bound.cpp and emit_form_state.cpp), run by
// the preview after every build and edit fold: `resetKey`/`resetValues` reset the controller,
// `formValue`, `triggerKey` and `validateKey` write into it, a changed value is reported to
// `onValidate`, and the `formState` flags reach their callbacks. The tree is painted before the
// controller is driven, so it is rebuilt until nothing it shows has changed (bounded).

#include "scene_build.hpp"
#include "scene_session.hpp"
#include "scene_session_slots.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli {

namespace forms = tessera::ui::forms;

namespace {

// A callee prop cell, or null when the frame has no such cell.
const eval::Value* prop_cell(const std::vector<SceneInstanceFrame>& frames, std::size_t frame,
                             const std::string& name) {
    if (frame >= frames.size() || frames[frame].scope == nullptr) {
        return nullptr;
    }
    const auto found = frames[frame].scope->find(name);
    return found == frames[frame].scope->end() ? nullptr : &found->second;
}

std::int64_t int_cell(const eval::Value* value) {
    const std::int32_t* number = value != nullptr ? value->as_int() : nullptr;
    return number != nullptr ? *number : 0;
}

// A settle round runs one more rebuild; a form that keeps changing its own state stops here.
constexpr int kMaxFormRounds = 4;

} // namespace

void PreviewSession::reset_form_state(std::size_t form_index) {
    PreviewFormState& state = *form_states_[form_index];
    forms::Form& controller = *state.controller;
    if (const eval::Value* list = prop_cell(frames_, state.form_frame, "prop::resetValues")) {
        if (const eval::List* entries = list->as_list()) {
            for (const eval::Value& entry : *entries) {
                const std::string* seed = entry.as_string();
                const std::size_t split = seed != nullptr ? seed->find('=') : std::string::npos;
                if (split == std::string::npos) {
                    continue;
                }
                if (const auto id = controller.find_field(seed->substr(0, split))) {
                    if (forms::FieldState* field = controller.mutable_field(*id)) {
                        field->initial = forms::FormValue::from_string(seed->substr(split + 1));
                    }
                }
            }
        }
    }
    controller.reset();
    field_arrays_.reset(state.binding.key, frames_);
    state.errors_visible = false;
    state.last_submit = {};
    state.report.clear();
    state.submit_count = 0;
    state.submitted = false;
}

void PreviewSession::drive_form(std::size_t form_index) {
    PreviewFormState& state = *form_states_[form_index];
    if (!state.controller) {
        return;
    }
    forms::Form& controller = *state.controller;
    const std::size_t count = state.binding.fields.size();
    const auto value_of = [&](const std::string& name) {
        const forms::FieldState* field = controller.field(name);
        return field != nullptr ? field->value.text : std::string();
    };
    if (state.value_seen.size() != count) {
        state.value_seen.clear();
        state.notified.clear();
        state.trigger_seen.assign(count, 0);
        for (const SceneFormField& field : state.binding.fields) {
            state.value_seen.push_back(value_of(field.name));
            state.notified.push_back(state.value_seen.back());
        }
    }
    const std::int64_t reset_key = int_cell(prop_cell(frames_, state.form_frame, "prop::resetKey"));
    if (reset_key != state.reset_key_seen) {
        state.reset_key_seen = reset_key;
        reset_form_state(form_index);
        state.stale = true;
    }
    for (std::size_t index = 0; index < count; ++index) {
        const SceneFormField& field = state.binding.fields[index];
        const auto id = controller.find_field(field.name);
        if (!id || index >= state.field_frames.size()) {
            continue;
        }
        if (field.form_value) {
            const eval::Value* cell =
                prop_cell(frames_, state.field_frames[index], "prop::formValue");
            const std::string* text = cell != nullptr ? cell->as_string() : nullptr;
            if (text != nullptr && *text != state.value_seen[index]) {
                state.value_seen[index] = *text;
                (void)controller.set_value(*id, forms::FormValue::from_string(*text));
                state.stale = true;
            }
        }
        if (field.trigger_key) {
            const std::int64_t key =
                int_cell(prop_cell(frames_, state.field_frames[index], "prop::triggerKey"));
            if (key != state.trigger_seen[index]) {
                state.trigger_seen[index] = key;
                (void)controller.touch(*id);
                state.stale = true;
            }
        }
    }
    const std::int64_t validate_key =
        int_cell(prop_cell(frames_, state.form_frame, "prop::validateKey"));
    if (validate_key != state.validate_key_seen) {
        state.validate_key_seen = validate_key;
        state.errors_visible = true;
        (void)controller.validate_all();
        (void)run_form_callback(state.binding.validate, state.binding.frame);
        state.stale = true;
    }
    apply_form_fields(form_index);
    // The widgets show what the controller holds, so the next fold does not write an old buffer
    // back over a reset or a `setValue`.
    for (const SceneFormField& field : state.binding.fields) {
        for (const auto& text_field : text_fields_) {
            if (field.widget != 0 && text_field != nullptr &&
                text_field->automation_id == field.widget &&
                std::string(text_field->editor.buffer().text()) != value_of(field.name)) {
                text_field->editor.set_text(value_of(field.name));
            }
        }
    }
    for (std::size_t index = 0; index < count; ++index) {
        const SceneFormField& field = state.binding.fields[index];
        const std::string value = value_of(field.name);
        if (value == state.notified[index]) {
            continue;
        }
        state.notified[index] = value;
        if (state.live && !field.on_validate.empty() &&
            run_form_callback(field.on_validate, field.frame, &value)) {
            state.stale = true;
        }
    }
    if (state.live) {
        bool dirty = false;
        for (const forms::FieldState& field : controller.fields()) {
            dirty = dirty || field.dirty;
        }
        const auto flag = [](bool on) { return std::string(on ? "1" : "0"); };
        const std::pair<const char*, std::string> current[] = {
            {"onDirty", flag(dirty)},
            {"onSubmitting", flag(state.last_submit.status == forms::SubmitStatus::Pending)},
            {"onSubmitted", flag(state.submitted)},
            {"onValid", flag(controller.valid())},
            {"onSubmitCount", std::to_string(state.submit_count)},
        };
        for (const auto& [event, value] : current) {
            const auto bound = state.binding.state_events.find(event);
            if (bound == state.binding.state_events.end()) {
                continue;
            }
            const auto [last, inserted] = state.flags.emplace(event, "0");
            if (last->second == value) {
                continue;
            }
            last->second = value;
            if (run_form_callback(bound->second, state.binding.frame, &value)) {
                state.stale = true;
            }
        }
    }
    state.live = true;
}

void PreviewSession::settle_forms() {
    if (forms_settling_) {
        return;
    }
    forms_settling_ = true;
    for (int round = 0; round < kMaxFormRounds; ++round) {
        bool stale = false;
        for (const auto& state : form_states_) {
            stale = stale || state->stale;
        }
        if (!stale) {
            break;
        }
        for (const auto& state : form_states_) {
            state->stale = false;
        }
        rebuild();
    }
    forms_settling_ = false;
}

} // namespace tessera::compiler::codegen::cli

// SPDX-License-Identifier: MIT

// State notifications of the generated form binding (docs/specs/forms-and-validation-v1.md
// section 10.4, ADR-107 follow-up). The react-hook-form `formState` flags and `reset()` have no
// state of their own in the generated component, so the lowering of `useForm` routes them through
// props of the library `Form`:
//
//   * `onDirty`, `onSubmitting`, `onSubmitted`, `onValid` carry "1" or "0" and `onSubmitCount` a
//     decimal in the `value` of a TextChangeEvent, and run only when the flag changes;
//   * `resetKey` is an int: every change of it resets the controller, which is how a handler
//     body's `reset()` (a setter) reaches the controller without a new IR action.
//
// A Field that binds `onValidate` is also told when the controller changes its value (a reset), so
// a mirror of the value in component state follows. None of it runs during the first build.

#include "core/emit_common.hpp"
#include "emit_forms.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {
namespace {

struct StateEvent {
    std::string_view prop;
    std::string_view member;
    std::string_view expression;
};

// The flag expressions read the controller (`form_N()`) or the binding's bookkeeping.
constexpr StateEvent kEvents[] = {
    {"onDirty", "last_dirty_", "dirty"},
    {"onSubmitting", "last_submitting_", "submitting"},
    {"onSubmitted", "last_submitted_", "submitted"},
    {"onValid", "last_valid_", "valid"},
    {"onSubmitCount", "last_count_", "count"},
};

bool has_event(const FormBinding& form, std::string_view prop) {
    for (const std::string& event : form.state_events) {
        if (event == prop) {
            return true;
        }
    }
    return false;
}

std::string accessor(const FormBinding& form) {
    return "form_" + std::to_string(form.ordinal) + "()";
}

} // namespace

void emit_form_state_members(CppWriter& writer, const FormBinding& form) {
    if (form_needs_live(form)) {
        writer.line("bool " + form.symbol + "live_ = false;");
    }
    if (!form.state_notify) {
        return;
    }
    writer.line("// Notification state (forms v1 section 10.4).");
    writer.line("std::size_t " + form.symbol + "submit_count_ = 0;");
    writer.line("bool " + form.symbol + "submitted_ = false;");
    writer.line("bool " + form.symbol + "last_dirty_ = false;");
    writer.line("bool " + form.symbol + "last_submitting_ = false;");
    writer.line("bool " + form.symbol + "last_submitted_ = false;");
    writer.line("bool " + form.symbol + "last_valid_ = false;");
    writer.line("std::size_t " + form.symbol + "last_count_ = 0;");
    writer.line("std::int64_t " + form.symbol + "reset_key_seen_ = 0;");
}

void emit_form_state_method_decl(CppWriter& writer, const FormBinding& form) {
    if (form.state_notify) {
        writer.line("void notify_form_state_" + std::to_string(form.ordinal) + "();");
    }
}

void emit_form_state_prologue(CppWriter& writer, const FormBinding& form) {
    if (!form.reset_key) {
        return;
    }
    const std::string instance = "this->" + instance_member(form.ordinal) + ".prop_resetKey_";
    writer.line("// A changed `resetKey` resets the controller once (a handler's reset()).");
    writer.line("if (" + instance + " != this->" + form.symbol + "reset_key_seen_) {");
    ++writer.indent;
    writer.line("this->" + form.symbol + "reset_key_seen_ = " + instance + ";");
    emit_form_bound_defaults(writer, form);
    writer.line("reset_form_" + std::to_string(form.ordinal) + "();");
    writer.line("return;");
    --writer.indent;
    writer.line("}");
}

void emit_form_state_epilogue(CppWriter& writer, const FormBinding& form) {
    if (form.state_notify) {
        writer.line("notify_form_state_" + std::to_string(form.ordinal) + "();");
    }
}

void emit_form_state_submit(CppWriter& writer, const FormBinding& form) {
    if (!form.state_notify) {
        return;
    }
    writer.line("++this->" + form.symbol + "submit_count_;");
    writer.line("this->" + form.symbol + "submitted_ = true;");
}

void emit_form_state_reset(CppWriter& writer, const FormBinding& form) {
    if (!form.state_notify) {
        return;
    }
    writer.line("this->" + form.symbol + "submit_count_ = 0;");
    writer.line("this->" + form.symbol + "submitted_ = false;");
}

void emit_form_field_notify(CppWriter& writer, const FormBinding& form,
                            const FormFieldBinding& field) {
    if (!field.on_validate) {
        return;
    }
    const std::string instance = "this->" + instance_member(field.ordinal) + ".";
    writer.line("if (this->" + form.symbol + "live_ && " + instance + "prop_onValidate_) {");
    ++writer.indent;
    writer.line("tessera::ui::TextChangeEvent notice;");
    writer.line("notice.value = state->value.text;");
    writer.line("notice.target_value = notice.value;");
    writer.line(instance + "prop_onValidate_(notice);");
    --writer.indent;
    writer.line("}");
}

void emit_form_state_source(CppWriter& writer, const ir::Component& component,
                            const FormBinding& form) {
    if (!form.state_notify) {
        return;
    }
    const std::string ordinal = std::to_string(form.ordinal);
    const std::string instance = "this->" + instance_member(form.ordinal) + ".";
    writer.open("void " + component.name + "::notify_form_state_" + ordinal + "()");
    writer.line("if (!this->" + form.symbol + "live_ || !this->" + form.symbol + "controller_) {");
    ++writer.indent;
    writer.line("return;");
    --writer.indent;
    writer.line("}");
    writer.line("[[maybe_unused]] bool dirty = false;");
    writer.line("for (const tessera::ui::forms::FieldState& state : " + accessor(form) +
                ".fields()) {");
    ++writer.indent;
    writer.line("dirty = dirty || state.dirty;");
    --writer.indent;
    writer.line("}");
    writer.line("[[maybe_unused]] const bool submitting = this->" + form.symbol +
                "last_submit_.status == tessera::ui::forms::SubmitStatus::Pending;");
    writer.line("[[maybe_unused]] const bool valid = " + accessor(form) + ".valid();");
    for (const StateEvent& event : kEvents) {
        if (!has_event(form, event.prop)) {
            continue;
        }
        const std::string member = "this->" + form.symbol + std::string(event.member);
        const bool count = event.expression == "count";
        const std::string current =
            count ? "this->" + form.symbol + "submit_count_"
                  : (event.expression == "submitted" ? "this->" + form.symbol + "submitted_"
                                                     : std::string(event.expression));
        writer.line("if (" + member + " != " + current + ") {");
        ++writer.indent;
        writer.line(member + " = " + current + ";");
        writer.line("if (" + instance + "prop_" + std::string(event.prop) + "_) {");
        ++writer.indent;
        writer.line("const std::string text = " +
                    (count ? "std::to_string(" + current + ")"
                           : "std::string(" + current + " ? \"1\" : \"0\")") +
                    ";");
        writer.line("tessera::ui::TextChangeEvent notice;");
        writer.line("notice.value = text;");
        writer.line("notice.target_value = notice.value;");
        writer.line(instance + "prop_" + std::string(event.prop) + "_(notice);");
        --writer.indent;
        writer.line("}");
        --writer.indent;
        writer.line("}");
    }
    writer.close("");
    writer.line("");
}

} // namespace tessera::compiler::codegen::internal

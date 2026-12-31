// SPDX-License-Identifier: MIT

// The component-driven half of the generated form binding (docs/specs/forms-bridge-v1.md section
// 10.4): a Field's `formValue` (`setValue`, a checkbox or select) is written into the controller,
// its `triggerKey` touches the field, and the Form's `resetValues`/`validateKey` carry
// `reset(values)` and `trigger()`. All of it reacts to a changed prop, against the last value
// seen, so nothing is emitted for a Form that uses none of them.

#include "core/emit_common.hpp"
#include "emit_forms.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {
namespace {

std::string value_seen(const FormBinding& form, const FormFieldBinding& field) {
    return "this->" + form_field_member(form.ordinal, field.symbol, "value_seen");
}

std::string trigger_seen(const FormBinding& form, const FormFieldBinding& field) {
    return "this->" + form_field_member(form.ordinal, field.symbol, "trigger_seen");
}

} // namespace

void emit_form_bound_members(CppWriter& writer, const FormBinding& form) {
    if (form.validate_key) {
        writer.line("std::int64_t " + form.symbol + "validate_key_seen_ = 0;");
    }
    for (const FormFieldBinding& field : form.fields) {
        if (field.form_value) {
            writer.line("std::string " +
                        form_field_member(form.ordinal, field.symbol, "value_seen") + ";");
        }
        if (field.trigger_key) {
            writer.line("std::int64_t " +
                        form_field_member(form.ordinal, field.symbol, "trigger_seen") + " = 0;");
        }
    }
}

void emit_form_bound_seed(CppWriter& writer, const FormBinding& form) {
    for (const FormFieldBinding& field : form.fields) {
        if (!field.form_value) {
            continue;
        }
        writer.line("if (const tessera::ui::forms::FieldState* seeded = this->" + form.symbol +
                    "controller_->field(");
        writer.line("        this->" + form_field_member(form.ordinal, field.symbol, "id") +
                    ")) {");
        ++writer.indent;
        writer.line(value_seen(form, field) + " = seeded->value.text;");
        --writer.indent;
        writer.line("}");
    }
}

void emit_form_bound_defaults(CppWriter& writer, const FormBinding& form) {
    if (!form.reset_values) {
        return;
    }
    writer.line("// `reset(values)`: the named fields take a new default before the reset.");
    writer.line("for (const std::string& seed : this->" + instance_member(form.ordinal) +
                ".prop_resetValues_) {");
    ++writer.indent;
    writer.line("const std::size_t split = seed.find('=');");
    writer.line("if (split == std::string::npos) {");
    ++writer.indent;
    writer.line("continue;");
    --writer.indent;
    writer.line("}");
    writer.line("const auto id = form_" + std::to_string(form.ordinal) +
                "().find_field(std::string_view(seed).substr(0, split));");
    writer.line("if (!id) {");
    ++writer.indent;
    writer.line("continue;");
    --writer.indent;
    writer.line("}");
    writer.line("if (tessera::ui::forms::FieldState* field = form_" + std::to_string(form.ordinal) +
                "().mutable_field(*id)) {");
    ++writer.indent;
    writer.line("field->initial = tessera::ui::forms::FormValue::from_string(");
    writer.line("    std::string_view(seed).substr(split + 1));");
    --writer.indent;
    writer.line("}");
    --writer.indent;
    writer.line("}");
}

void emit_form_bound_apply(CppWriter& writer, const FormBinding& form) {
    const std::string controller = "form_" + std::to_string(form.ordinal) + "()";
    for (const FormFieldBinding& field : form.fields) {
        const std::string instance = "this->" + instance_member(field.ordinal) + ".";
        const std::string id = "this->" + form_field_member(form.ordinal, field.symbol, "id");
        if (field.form_value) {
            writer.line("// `setValue`, or a checkbox or select of Field `" + field.symbol + "`.");
            writer.line("if (" + instance + "prop_formValue_ != " + value_seen(form, field) +
                        ") {");
            ++writer.indent;
            writer.line(value_seen(form, field) + " = " + instance + "prop_formValue_;");
            writer.line("(void)" + controller + ".set_value(");
            writer.line("    " + id + ", tessera::ui::forms::FormValue::from_string(" +
                        value_seen(form, field) + "));");
            --writer.indent;
            writer.line("}");
        }
        if (field.trigger_key) {
            writer.line("if (" + instance + "prop_triggerKey_ != " + trigger_seen(form, field) +
                        ") {");
            ++writer.indent;
            writer.line(trigger_seen(form, field) + " = " + instance + "prop_triggerKey_;");
            writer.line("(void)" + controller + ".touch(" + id + ");");
            --writer.indent;
            writer.line("}");
        }
    }
    if (form.validate_key) {
        const std::string prop = "this->" + instance_member(form.ordinal) + ".prop_validateKey_";
        writer.line("if (" + prop + " != this->" + form.symbol + "validate_key_seen_) {");
        ++writer.indent;
        writer.line("this->" + form.symbol + "validate_key_seen_ = " + prop + ";");
        writer.line("(void)validate_form_" + std::to_string(form.ordinal) + "();");
        --writer.indent;
        writer.line("}");
    }
}

} // namespace tessera::compiler::codegen::internal

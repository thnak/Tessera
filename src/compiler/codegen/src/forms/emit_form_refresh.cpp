// SPDX-License-Identifier: MIT

// The controller-to-Field half of the generated form binding: the value cell, the editor buffer and
// the surfaced issues of one Field. Every assignment is value-guarded.

#include "core/emit_common.hpp"
#include "emit_forms.hpp"

#include <algorithm>
#include <string>

namespace tessera::compiler::codegen::internal {

void emit_form_field_refresh(CppWriter& writer, const FormBinding& form,
                             const FormFieldBinding& field) {
    const std::string member = "this->" + form_field_member(form.ordinal, field.symbol, "id");
    writer.line("if (const tessera::ui::forms::FieldState* state =");
    writer.line("        this->form_" + std::to_string(form.ordinal) + "().field(" + member +
                ")) {");
    ++writer.indent;
    const std::string instance = "this->" + instance_member(field.ordinal) + ".";
    emit_form_field_value_cell(writer, form, field);
    if (field.text_widget) {
        emit_form_field_buffer_sync(writer, field);
    }
    writer.line("// Surface issues only after interaction or an explicit validate/submit.");
    writer.line("const bool show_errors = state->touched || state->dirty ||");
    writer.line("    this->" + form.symbol + "errors_visible_;");
    writer.line("std::string first_error;");
    writer.line("if (show_errors) {");
    ++writer.indent;
    writer.line("for (const tessera::ui::forms::FormIssue& issue : state->issues) {");
    ++writer.indent;
    writer.line("if (issue.severity == tessera::ui::forms::IssueSeverity::Error) {");
    ++writer.indent;
    writer.line("first_error = issue.message;");
    writer.line("break;");
    --writer.indent;
    writer.line("}");
    --writer.indent;
    writer.line("}");
    --writer.indent;
    writer.line("}");
    writer.line("if (" + instance + "prop_error_ != first_error) {");
    ++writer.indent;
    writer.line(instance + "prop_error_ = std::move(first_error);");
    writer.line(instance + "mark_all_dirty();");
    writer.line(instance + "schedule_update();");
    --writer.indent;
    writer.line("}");
    writer.line("std::vector<std::string> errors;");
    writer.line("if (show_errors) {");
    ++writer.indent;
    writer.line("errors.reserve(state->issues.size());");
    writer.line("for (const tessera::ui::forms::FormIssue& issue : state->issues) {");
    ++writer.indent;
    writer.line("errors.push_back(issue.message);");
    --writer.indent;
    writer.line("}");
    --writer.indent;
    writer.line("}");
    writer.line("if (" + instance + "prop_errors_ != errors) {");
    ++writer.indent;
    writer.line(instance + "prop_errors_ = std::move(errors);");
    writer.line(instance + "mark_all_dirty();");
    writer.line(instance + "schedule_update();");
    --writer.indent;
    writer.line("}");
    --writer.indent;
    writer.line("}");
}

void emit_form_field_repaint(CppWriter& writer, const FormBinding& form) {
    for (const FormFieldBinding& field : form.fields) {
        writer.line("this->" + instance_member(field.ordinal) + ".apply_state();");
    }
}

void emit_form_validate_source(CppWriter& writer, const ir::Component& component,
                               const FormPlan& plan, const FormBinding& form) {
    const std::string ordinal = std::to_string(form.ordinal);
    writer.open("bool " + component.name + "::" + "validate_form_" + ordinal + "()");
    writer.line("seed_form_" + ordinal + "();");
    writer.line("this->" + form.symbol + "errors_visible_ = true;");
    const bool gated = std::ranges::any_of(plan.arrays, [&](const FieldArrayBinding& array) {
        return array.form_ordinal == form.ordinal;
    });
    writer.line(std::string(gated ? "" : "const ") + "bool valid = form_" + ordinal +
                "().validate_all();");
    emit_field_array_validate(writer, plan, form);
    writer.line("if (this->" + instance_member(form.ordinal) + ".prop_validate_) {");
    ++writer.indent;
    writer.line("this->" + instance_member(form.ordinal) + ".prop_validate_();");
    --writer.indent;
    writer.line("}");
    writer.line("apply_form_fields_" + ordinal + "();");
    emit_form_field_repaint(writer, form);
    writer.line("return valid;");
    writer.close("");
    writer.line("");
}

} // namespace tessera::compiler::codegen::internal

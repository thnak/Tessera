// SPDX-License-Identifier: MIT

// "Touched" by focus (docs/specs/forms-and-validation-v1.md sections 1 and 2: a field the user
// interacted with or blurred is touched; the default trigger is blur plus submit). A text widget
// already uses seven of a node's eight binding slots, so the two listeners sit on the Form's host
// node, which every Focus and Blur of its slot content bubbles through. An event carries no
// target, so the binding remembers which field held focus and touches that one when it blurs.

#include "core/emit_common.hpp"
#include "emit_forms.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {
namespace {

std::string focused_member(const FormBinding& form) {
    return form.symbol + "focused_";
}

std::string focus_method(unsigned ordinal) {
    return "form_" + std::to_string(ordinal) + "_focus_entered";
}

std::string blur_method(unsigned ordinal) {
    return "form_" + std::to_string(ordinal) + "_focus_left";
}

} // namespace

void emit_form_focus_members(CppWriter& writer, const FormBinding& form) {
    writer.line("// The field holding focus; its blur marks it touched.");
    writer.line("tessera::ui::forms::FieldId " + focused_member(form) +
                " = tessera::ui::forms::kInvalidFieldId;");
    writer.line("void " + focus_method(form.ordinal) + "();");
    writer.line("void " + blur_method(form.ordinal) + "();");
}

void emit_form_focus_adapters(CppWriter& writer, const ir::Component& component,
                              const FormBinding& form) {
    for (const std::string& method : {focus_method(form.ordinal), blur_method(form.ordinal)}) {
        writer.open("void " + method + "_adapter(void* context, const tessera::ui::Event&)");
        writer.line("static_cast<" + component.name + "*>(context)->" + method + "();");
        writer.close("");
    }
}

void emit_form_focus_bindings(CppWriter& writer, const std::string& variable,
                              const FormBinding& form) {
    if (form.fields.empty()) {
        return;
    }
    writer.line(variable + "->bind_event(tessera::ui::EventType::Focus, &" +
                focus_method(form.ordinal) + "_adapter, this);");
    writer.line(variable + "->bind_event(tessera::ui::EventType::Blur, &" +
                blur_method(form.ordinal) + "_adapter, this);");
}

void emit_form_focus_source(CppWriter& writer, const ir::Component& component,
                            const FormBinding& form) {
    const std::string focused = "this->" + focused_member(form);
    writer.open("void " + component.name + "::" + focus_method(form.ordinal) + "()");
    writer.line(focused + " = tessera::ui::forms::kInvalidFieldId;");
    for (const FormFieldBinding& field : form.fields) {
        const std::string widget =
            "this->" + form_field_member(form.ordinal, field.symbol, "widget");
        const std::string state = widget + "->pseudo_state(), tessera::ui::style::PseudoState::";
        writer.open("if (" + widget + " != nullptr && (tessera::ui::style::has_state(" + state +
                    "Focus) || tessera::ui::style::has_state(" + state + "FocusWithin)))");
        writer.line(focused + " = " + form_field_member(form.ordinal, field.symbol, "id") + ";");
        writer.close("");
    }
    writer.close("");
    writer.line("");

    writer.open("void " + component.name + "::" + blur_method(form.ordinal) + "()");
    writer.line("if (" + focused + " == tessera::ui::forms::kInvalidFieldId) {");
    writer.line("    return;");
    writer.line("}");
    writer.line("(void)form_" + std::to_string(form.ordinal) + "().touch(" + focused + ");");
    writer.line(focused + " = tessera::ui::forms::kInvalidFieldId;");
    writer.line("apply_form_fields_" + std::to_string(form.ordinal) + "();");
    for (const FormFieldBinding& field : form.fields) {
        writer.line("this->" + instance_member(field.ordinal) + ".apply_state();");
    }
    writer.close("");
    writer.line("");
}

void emit_form_focus_before_submit(CppWriter& writer, const FormBinding& form) {
    writer.line(
        "// Enter submits while its field still has focus: the user has interacted with it.");
    writer.line("(void)form_" + std::to_string(form.ordinal) + "().touch(this->" +
                focused_member(form) + ");");
}

} // namespace tessera::compiler::codegen::internal

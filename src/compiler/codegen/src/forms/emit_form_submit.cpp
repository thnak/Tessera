// SPDX-License-Identifier: MIT

// Enter-to-submit wiring of the generated form-state binding (issue #1140 item 2,
// docs/specs/forms-and-validation-v1.md section 5.3): a plain Enter in a single-line form-bound
// widget submits the owning Form through the runtime's submit action (never a scene binding: the
// editor takes six of the node's eight slots). The editor itself is emit_form_text.cpp. Split out
// of `emit_forms.cpp`/`emit_composition.cpp`, which are at their line budgets.

#include "emit_forms.hpp"

#include <string>

namespace tessera::compiler::codegen::internal {

const FormFieldBinding* first_text_field_of(const FormBinding& form) {
    for (const FormFieldBinding& field : form.fields) {
        if (field.text_widget) {
            return &field;
        }
    }
    return nullptr;
}

void emit_form_text_editor_include(CppWriter& writer, const FormPlan& plan) {
    for (const FormBinding& form : plan.forms) {
        if (first_text_field_of(form) != nullptr) {
            writer.line("#include \"tessera/ui/text/text_input_runtime.hpp\"");
            break;
        }
    }
}

void emit_form_field_submit_trampoline(CppWriter& writer, const ir::Component& component,
                                       unsigned form_ordinal, const FormFieldBinding& field) {
    // Enter in the widget submits the form: the runtime's submit action. It runs after the
    // widget's own `onSubmit` handler, exactly like the submit button's click.
    writer.open("void " + form_field_submit_action(form_ordinal, field.symbol) + "(void* context)");
    writer.line("auto* component = static_cast<" + std::string(component.name) + "*>(context);");
    writer.line("(void)component->submit_form_" + std::to_string(form_ordinal) + "();");
    writer.close("");
}

} // namespace tessera::compiler::codegen::internal

// SPDX-License-Identifier: MIT

// Submit/reset button wiring of the generated form-state binding (issue #1134,
// docs/specs/forms-and-validation-v1.md section 5.3). A `<button type="submit"|"reset">` lowers to
// the `form::submit`/`form::reset` click action; the plan records which Form owns each, so the
// click adapter calls the owner's `submit_form_N()`/`reset_form_N()` and nothing is evaluated in
// the generated code beyond that call.

#include "core/emit_common.hpp"
#include "emit_forms.hpp"

#include <string>
#include <utility>

namespace tessera::compiler::codegen::internal {

void append_form_button_adapters(const FormPlan& plan, std::vector<EventAdapter>& adapters) {
    for (const FormBinding& form : plan.forms) {
        for (const FormButtonBinding& button : form.buttons) {
            EventAdapter adapter;
            adapter.ordinal = button.ordinal;
            adapter.jsx_name = "onClick";
            adapter.event_type = "tessera::ui::EventType::Click";
            adapter.function = "event_adapter_" + std::to_string(button.ordinal) + "_onClick";
            // The result of a submit is state (report_/last_submit_) read through the binding.
            adapter.call = "(void)event; (void)component->" +
                           std::string(button.reset ? "reset_form_" : "submit_form_") +
                           std::to_string(form.ordinal) + "();";
            adapters.push_back(std::move(adapter));
        }
    }
}

void emit_form_reset_source(CppWriter& writer, const ir::Component& component, const FormPlan& plan,
                            const FormBinding& form) {
    const std::string ordinal = std::to_string(form.ordinal);
    writer.open("void " + component.name + "::reset_form_" + ordinal + "()");
    writer.line("seed_form_" + ordinal + "();");
    emit_field_array_reset(writer, plan, form);
    writer.line("form_" + ordinal + "().reset();");
    writer.line("// A reset form is pristine again: no surfaced issues, no submit report.");
    writer.line("this->" + form.symbol + "errors_visible_ = false;");
    writer.line("this->" + form.symbol + "last_submit_ = {};");
    writer.line("this->" + form.symbol + "report_.clear();");
    emit_form_state_reset(writer, form);
    writer.line("apply_form_fields_" + ordinal + "();");
    for (const FormFieldBinding& field : form.fields) {
        writer.line("this->" + instance_member(field.ordinal) + ".apply_state();");
    }
    writer.close("");
    writer.line("");
}

} // namespace tessera::compiler::codegen::internal

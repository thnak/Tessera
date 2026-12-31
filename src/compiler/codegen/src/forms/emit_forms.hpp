// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "events/emit_events.hpp"
#include "form_binding.hpp"

#include <string>
#include <vector>

// Emission of the generated form-state binding of the library `Form` component
// (docs/specs/forms-and-validation-v1.md section 5.2, docs/design/compiler.md section 11). The
// caller component owns the controller; this emitter writes its header members/methods, the
// seeding plus Field `value`/`error`/`errors` refresh, submit/validate with focus-first-invalid,
// and the edit-event adapters that route a text edit into the controller. No rule is evaluated
// here: `required`/`validators` become `SyncRule` data the forms library evaluates.
namespace tessera::compiler::codegen::internal {

// The extra public headers a component with form bindings needs.
void emit_form_includes(CppWriter& writer, const FormPlan& plan);

// The controller/field members and the public binding methods on the component struct.
void emit_form_declarations(CppWriter& writer, const FormPlan& plan);

// `seed_form_N(); apply_form_fields_N();` immediately after `apply_props()` in build(), before any
// slot content is built, so a Field builds against the seeded controller.
void emit_form_build_calls(CppWriter& writer, const FormPlan& plan);

// `apply_form_fields_N();` after `apply_props()` in apply_state().
void emit_form_state_calls(CppWriter& writer, const FormPlan& plan);

// The anonymous-namespace edit adapters (one per text Field) plus the focus helper.
void emit_form_adapters(CppWriter& writer, const ir::Component& component, const FormPlan& plan);

// One click adapter per `<button type="submit"|"reset">` of the plan, appended to the scene event
// adapters so emit_event_bindings binds them like any other onClick.
void append_form_button_adapters(const FormPlan& plan, std::vector<EventAdapter>& adapters);

// `reset_form_N()`: restores the seeded values, clears touched/dirty/issues and the report.
void emit_form_reset_source(CppWriter& writer, const ir::Component& component, const FormPlan& plan,
                            const FormBinding& form);

// `apply_form_fields_N()` for one Field: controller value and issues to its props
// (emit_form_refresh.cpp).
void emit_form_field_refresh(CppWriter& writer, const FormBinding& form,
                             const FormFieldBinding& field);

// One `SyncRule` record per rule of a Field (emit_form_rules.cpp).
void emit_form_rules(CppWriter& writer, const FormBinding& form, const FormFieldBinding& field);

// State notifications (emit_form_state.cpp): the members and method of one Form's
// `onDirty`/`onSubmitting`/`onSubmitted`/`onValid`/`onSubmitCount` callbacks and of its `resetKey`
// prop, the reset-key check and field-value notification that open/close
// `apply_form_fields_N()`, and the submit bookkeeping. All of it is empty for a Form that binds
// none of those props, so a plain Form generates exactly what it did before.
void emit_form_state_members(CppWriter& writer, const FormBinding& form);
void emit_form_state_method_decl(CppWriter& writer, const FormBinding& form);
void emit_form_state_prologue(CppWriter& writer, const FormBinding& form);
void emit_form_state_epilogue(CppWriter& writer, const FormBinding& form);
void emit_form_state_submit(CppWriter& writer, const FormBinding& form);
void emit_form_state_reset(CppWriter& writer, const FormBinding& form);
void emit_form_state_source(CppWriter& writer, const ir::Component& component,
                            const FormBinding& form);
void emit_form_field_notify(CppWriter& writer, const FormBinding& form,
                            const FormFieldBinding& field);

// Component-driven values (emit_form_bound.cpp): the last-seen members, their seeding, the new
// defaults of `reset(values)`, and the `formValue`/`triggerKey`/`validateKey` reactions.
void emit_form_bound_members(CppWriter& writer, const FormBinding& form);
void emit_form_bound_seed(CppWriter& writer, const FormBinding& form);
void emit_form_bound_defaults(CppWriter& writer, const FormBinding& form);
void emit_form_bound_apply(CppWriter& writer, const FormBinding& form);

// Touched-on-blur (emit_form_focus.cpp): the remembered focused field, and the two listeners
// on the Form instance's host node.
void emit_form_focus_members(CppWriter& writer, const FormBinding& form);
void emit_form_focus_adapters(CppWriter& writer, const ir::Component& component,
                              const FormBinding& form);
void emit_form_focus_bindings(CppWriter& writer, const std::string& variable,
                              const FormBinding& form);
void emit_form_focus_source(CppWriter& writer, const ir::Component& component,
                            const FormBinding& form);

// Enter-to-submit wiring (issue #1140 item 2; emit_form_submit.cpp): the first text Field of a
// Form, the editor-types include, one widget's editor members and buffer sync, its submit
// trampoline, and the slot-widget editor install.
[[nodiscard]] const FormFieldBinding* first_text_field_of(const FormBinding& form);
void emit_form_text_editor_include(CppWriter& writer, const FormPlan& plan);
void emit_form_field_editor_members(CppWriter& writer, const FormFieldBinding& field);
// The Field's `value` cell (and its `onValidate` notice); empty for a secure widget.
void emit_form_field_value_cell(CppWriter& writer, const FormBinding& form,
                                const FormFieldBinding& field);
void emit_form_field_buffer_sync(CppWriter& writer, const FormFieldBinding& field);
void emit_form_field_submit_trampoline(CppWriter& writer, const ir::Component& component,
                                       unsigned form_ordinal, const FormFieldBinding& field);
void emit_form_slot_widget_editor(CppWriter& writer, const std::string& variable,
                                  const FormFieldBinding& form);

// Field arrays (ADR-165; emit_field_array.cpp). The component owning a Form also owns the
// `forms::FieldArray` of each `FieldArray` in it; a row component borrows its row's Form from it.
void emit_field_array_declarations(CppWriter& writer, const FormPlan& plan);
void emit_field_array_adapters(CppWriter& writer, const ir::Component& component,
                               const FormPlan& plan);
void emit_field_array_source(CppWriter& writer, const ir::Component& component,
                             const FormPlan& plan);
void emit_borrowed_form_accessor(CppWriter& writer, const ir::Component& component,
                                 const FormBinding& form);
void emit_borrowed_form_seed(CppWriter& writer, const FormBinding& form);
// Owner submit: every row is validated; `focus_field_array_rows` runs when no own field failed.
void emit_field_array_submit_gate(CppWriter& writer, const FormPlan& plan, const FormBinding& form);
// Around a successful submit's `onSubmit`: fill the state the handler reads, then empty it.
void emit_field_array_data(CppWriter& writer, const FormPlan& plan, const FormBinding& form,
                           bool clear);
void emit_field_array_validate(CppWriter& writer, const FormPlan& plan, const FormBinding& form);
void emit_field_array_focus(CppWriter& writer, const FormPlan& plan, const FormBinding& form);
void emit_field_array_reset(CppWriter& writer, const FormPlan& plan, const FormBinding& form);

// `apply_state()` on every Field of a Form, and `validate_form_N()` (emit_form_refresh.cpp).
void emit_form_field_repaint(CppWriter& writer, const FormBinding& form);
void emit_form_validate_source(CppWriter& writer, const ir::Component& component,
                               const FormPlan& plan, const FormBinding& form);

// The binding method bodies: seeding, field refresh, validate, submit, focus setter and the edit
// handlers.
[[nodiscard]] bool emit_form_source(CppWriter& writer, const ir::Component& component,
                                    const FormPlan& plan, std::string& error);

} // namespace tessera::compiler::codegen::internal

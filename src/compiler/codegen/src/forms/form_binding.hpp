// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "events/emit_controlled.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// The generated form-state binding of the library `Form` component
// (docs/specs/forms-and-validation-v1.md section 5.2, docs/design/compiler.md section 11).
//
// `Form` and `Field` stay ordinary declared components: their IR is data and their generated
// structs are the same as any other component's. The *binding* lives in the component that owns the
// `Form` instance (the caller), because the `Field` instances are caller-owned slot content and
// component instances are never inlined. For every `Form` instance the caller gets one
// `tessera::ui::forms::Form` controller member; the collector below records the seed list, the
// Field bindings (by `name`) and their controller rules. Codegen emits the seeding, the
// controller -> Field `value`/`error`/`errors` refresh, submit/validate and focus-first-invalid
// paths from this plan; no validation rule is evaluated in generated code, the forms library is.
namespace tessera::compiler::codegen::internal {

// One controller rule distilled from a Field's `required`/`validators` prop data. The forms library
// evaluates it (docs/specs/forms-and-validation-v1.md section 8.1).
struct FormRule {
    enum class Kind : std::uint8_t {
        Required,
        MinLength,
        MaxLength,
        Pattern,
        NumMin,  // NumericRange with only a lower bound (`number`)
        NumMax,  // NumericRange with only an upper bound (`number`)
        OneOf,   // `options`
        EqualTo, // `pattern` holds the other field's name
        Decimal  // DecimalRange: `low`/`high`, both optional
    };
    Kind kind = Kind::Required;
    std::int64_t number = 0;            // MinLength/MaxLength/NumMin/NumMax bound
    std::string pattern;                // Pattern glob, or the EqualTo target name
    std::vector<std::string> options{}; // OneOf members
    std::string code{};                 // optional issue code override (`code:` modifier)
    std::string message{};              // optional issue message override (`message:` modifier)
    bool skip_empty = false;            // the `optional` field modifier
    std::optional<double> low{};        // Decimal bounds (`decMin`/`decGt`, `decMax`/`decLt`)
    std::optional<double> high{};
    bool open = false; // the Decimal bound itself is refused (`decGt`/`decLt`)
};

struct FormFieldBinding {
    unsigned ordinal = 0;        // Field instance pre-order ordinal (generated child_N_/node_N)
    unsigned form_ordinal = 0;   // enclosing Form instance pre-order ordinal
    std::string name;            // literal `name` prop: the stable form path
    std::string symbol;          // sanitized name used in generated member names
    unsigned widget_ordinal = 0; // first slot child, or 0 when the Field wraps nothing
    bool text_widget = false;    // the slot root is a TextInput/TextArea (edit wiring is generated)
    bool form_value = false;     // the Field has `formValue`: a change is written to the controller
    bool trigger_key = false;    // the Field has `triggerKey`: a change touches the field
    const ir::Node* widget = nullptr; // that slot root; borrowed from the module
    // The settings and member names of a text widget's generated editor, as for an unbound field.
    ControlledInput input{};
    bool on_validate =
        false; // the Field binds `onValidate`: also told when the controller sets the value
    std::vector<FormRule> rules; // required/validators as data, deduped, declaration order
};

// A `<button type="submit"|"reset">` inside the Form (#1134): its click runs the controller action.
struct FormButtonBinding {
    unsigned ordinal = 0; // Button node pre-order ordinal
    bool reset = false;   // false: submit
};

// A `FieldArray` instance inside a Form (ADR-165): the component that owns the Form also owns the
// `forms::FieldArray` model and lends it to the row instances.
struct FieldArrayBinding {
    unsigned ordinal = 0;      // FieldArray instance pre-order ordinal
    unsigned form_ordinal = 0; // enclosing Form
    unsigned row_ordinal = 0;  // the list template node that makes a row
    std::string name;          // the array's path
    std::string symbol;        // sanitized name used in generated member names
    std::string rows_state;    // the int[] state holding the row keys
    std::string data_state;    // the state a submit fills with the values, or empty
    std::vector<std::string> columns;
    std::vector<std::vector<std::string>> seed; // one value per column and row
    std::int64_t max_rows = 64;
};

struct FormBinding {
    // A row of a field array: the controller is the array's row form, found by the `rowKey` prop.
    bool borrowed = false;
    std::string array_symbol; // borrowed only
    unsigned ordinal = 0;     // Form instance pre-order ordinal
    std::string symbol;       // sanitized component id, e.g. `form_2_`
    std::vector<FormFieldBinding> fields;
    std::vector<FormButtonBinding> buttons;
    // Which of the state props the Form instance sets (ADR-107 follow-up): the notification
    // callbacks, in the order of `kFormStateProps`, and the `resetKey` prop.
    std::vector<std::string> state_events;
    bool reset_key = false;
    bool reset_values = false; // `resetValues`: new defaults applied by a `resetKey` reset
    bool validate_key = false; // `validateKey`: a change validates the whole form
    bool state_notify = false; // any of the above: the binding keeps the notification state
};

// True when the binding needs the `live_` flag: notifications must not run while the first build
// seeds the controller (a setter during build would be a state change during render).
[[nodiscard]] inline bool form_needs_live(const FormBinding& form) {
    if (form.state_notify) {
        return true;
    }
    for (const FormFieldBinding& field : form.fields) {
        if (field.on_validate) {
            return true;
        }
    }
    return false;
}

struct FormPlan {
    std::vector<FormBinding> forms;
    std::vector<FieldArrayBinding> arrays;

    [[nodiscard]] bool empty() const {
        return forms.empty();
    }
    [[nodiscard]] const FormBinding* form(unsigned ordinal) const;
    [[nodiscard]] const FormFieldBinding* field(unsigned ordinal) const;
};

// Collects the form bindings of one component. Rejected loudly with `error` (the caller turns it
// into TESSERA_CODEGEN_UNSUPPORTED): a nested `Form`, a Field inside a Form without a static
// `name`, a duplicate field name, an explicit `value`/`defaultValue`/`error`/`errors` on a
// form-bound Field (the controller owns those props), a non-literal `initial`/`required`/
// `validators`, a malformed `name=value` seed, an unknown validator rule, a rule count beyond
// the forms model's cap, or a `form::submit`/`form::reset` Button outside a Form.
[[nodiscard]] bool collect_form_plan(const ir::IrModule& module, const ir::Component& component,
                                     FormPlan& plan, std::string& error);

// Reads the literal props of a `FieldArray` instance (form_binding_arrays.cpp).
[[nodiscard]] bool parse_field_array(const ir::Node& node, FieldArrayBinding& array,
                                     std::string& error);

// Fills `field.input` from the text widget of a form-bound Field (emit_form_text.cpp).
[[nodiscard]] bool describe_form_text_input(const ir::Component& component, FormFieldBinding& field,
                                            std::string& error);

// Parses the `required` flag and the `validators` strings of one form-bound Field into
// `field.rules` (form_binding_rules.cpp); `error` is the TESSERA_CODEGEN_UNSUPPORTED text.
[[nodiscard]] bool parse_field_rules(const ir::Node& node, FormFieldBinding& field,
                                     std::string& error);

// True when the component record is the library component declared by the compiler (`Field` or
// `Form`); a project component of the same name wins and is not recognized here.
[[nodiscard]] bool is_library_component(const ir::Component& component, std::string_view name);

// The generated member names of one form binding.
[[nodiscard]] std::string form_member(unsigned ordinal);
[[nodiscard]] std::string form_field_member(unsigned ordinal, std::string_view symbol,
                                            std::string_view suffix);

// The generated edit-callback names of one form-bound text Field: the component method and its
// scene-event adapter.
[[nodiscard]] std::string form_field_handler(unsigned form_ordinal, std::string_view symbol);
[[nodiscard]] std::string form_field_adapter(unsigned form_ordinal, std::string_view symbol);

// The generated submit-action names of one form-bound text Field (issue #1140 item 2): the
// `TextInputRuntime` submit-action trampoline that calls `submit_form_<ordinal>()`, and the
// per-field editor/runtime member names (the form binding owns an edit controller for its
// widgets, exactly like a controlled field; the controller owns the value, the editor owns the
// typing).
[[nodiscard]] std::string form_field_submit_action(unsigned form_ordinal, std::string_view symbol);
[[nodiscard]] std::string form_text_editor_member(unsigned widget_ordinal);
[[nodiscard]] std::string form_text_runtime_member(unsigned widget_ordinal);

// A Field name as a member-name suffix: every non-alphanumeric byte becomes `_`.
[[nodiscard]] std::string form_symbol(std::string_view text);

} // namespace tessera::compiler::codegen::internal

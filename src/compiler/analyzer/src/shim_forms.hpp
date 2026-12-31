// SPDX-License-Identifier: MIT

// The react-hook-form / zod bridge of the shim pass (ADR-107 follow-up, docs/specs/
// forms-and-validation-v1.md section 10.4): shared types of the three files that lower `useForm`.
//
//   shim_forms_zod.cpp  reads a `z.object({...})` expression into per-field rule data;
//   shim_forms_jsx.cpp  rewrites `<form>`, `register`, `Controller` and error reads into the
//   library
//                       `Form` and `Field`;
//   shim_forms.cpp      the component pass: the `useForm` statement, state mirrors, handlers.
//
// Nothing here evaluates anything: a schema is read as data and every rule leaves as one entry of
// a Field's `validators` list (the encoding of section 5.2), which the forms library evaluates.
#pragma once

#include "tessera/compiler/jsx/diagnostic.hpp"
#include "tessera/compiler/jsx/module_ast.hpp"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::jsx::shim {

struct FormsLocals {
    std::string use_form;
    std::string controller;
    std::string use_watch;
    std::string use_field_array;
    std::string zod_resolver;
    std::string z;

    [[nodiscard]] bool any() const {
        return !use_form.empty() || !controller.empty() || !use_watch.empty() ||
               !use_field_array.empty();
    }
};

namespace forms {
struct FormsEdits;
} // namespace forms

// Records the local name of an imported forms-shim binding.
void note_forms_import(FormsLocals& locals, std::string_view package, std::string_view name,
                       std::string_view local);

// The pass over every component of `module` that calls `useForm`.
void rewrite_forms(Module& module, DiagnosticSink& sink, const FormsLocals& locals,
                   forms::FormsEdits* edits = nullptr);

namespace forms {

// One field a schema or a `register` option set describes. `validators` is the Field's rule list in
// the form-binding encoding (required, minLength:N, numMin:N, oneOf:A|B, equalTo:F, message:T ...).
struct FieldSpec {
    std::string name; // dotted path
    bool numeric = false;
    bool decimal = false; // numeric without `.int()`: read with parseFloatOr
    bool boolean = false; // read as `value === "true"`
    bool optional = false;
    std::optional<std::string> initial;
    std::vector<std::string> validators;
    bool has_required = false;
};

struct Schema {
    std::vector<FieldSpec> fields;

    [[nodiscard]] FieldSpec* find(std::string_view name);
};

// Reads `z.object({...})` (nested objects flatten to dotted names; `.refine((d) => d.a === d.b)`
// becomes `equalTo`). A constraint the rule matrix cannot express is dropped with a Warning
// diagnostic naming the field path; syntax outside the subset is an Error. False when `init` is not
// a `z.object` call at all.
[[nodiscard]] bool read_zod_schema(const Expr& init, std::string_view z_local, DiagnosticSink& sink,
                                   Schema& out);

// The literal spellings the readers share.
[[nodiscard]] std::optional<std::string> literal_text(const Expr& expr);
[[nodiscard]] const Expr* property(const Expr& object, std::string_view key);

// A text edit of the codemod (forms_codemod.hpp): the shim records one for every AST change it
// makes when the caller asks, so the same decisions rewrite the source text.
struct TextEdit {
    std::uint32_t offset = 0;
    std::uint32_t length = 0;
    std::string text;
};

struct FormsEdits {
    std::string_view source;
    std::vector<TextEdit> edits;

    void replace(const Span& span, std::string text) {
        edits.push_back(TextEdit{span.offset, span.length, std::move(text)});
    }
};

// One `formState` flag the Form reports through a callback prop: `onDirty` -> the local the author
// destructured (`isDirty`), kept as a state of the same name; `setter` is its setter's name.
struct FlagState {
    std::string prop; // onDirty, onSubmitting, onSubmitted, onValid, onSubmitCount
    std::string state;
    std::string setter;
    std::string handler; // the declared handler the Form prop names (a callback prop takes a name)
    bool count = false;
};

// Everything the component pass learned from the `useForm` statement and its handlers, handed to
// the JSX rewrite (shim_forms_jsx.cpp), which adds the fields it finds.
struct FormContext {
    DiagnosticSink* sink = nullptr;
    FormsLocals locals;
    std::string register_name;
    std::string handle_name;
    std::string reset_name;
    std::string control_name;
    std::string watch_name;     // `watch`, empty when not destructured
    std::string values_name;    // `getValues`
    std::string set_value_name; // `setValue`
    std::string trigger_name;   // `trigger`
    std::string errors_name;
    std::set<std::string> pushed;     // fields the component sets: their Field takes `formValue`
    std::set<std::string> triggered;  // fields `trigger("x")` names: their Field takes `triggerKey`
    std::set<std::string> checkboxes; // fields whose widget is a checkbox: booleans
    std::vector<std::pair<std::string, Span>> named; // names the calls use; each must be registered
    bool reset_values = false; // a `reset(values)`: the Form takes `resetValues`
    bool validate_key = false; // a `trigger()`: the Form takes `validateKey`
    std::vector<FlagState> flags;
    std::string reset_state; // the resetKey state, empty without `reset`
    std::string reset_setter;
    Schema schema; // the zod schema, if the resolver named one
    std::vector<std::pair<std::string, std::string>> defaults; // defaultValues in order
    std::set<std::string> defaults_numeric; // the defaults written as number literals
    std::set<std::string> defaults_decimal; // of those, the ones with a fraction
    std::set<std::string> defaults_boolean; // the defaults written as `true`/`false`
    ExprPtr submit_handler;                 // the handleSubmit argument, an identifier or an arrow
    bool submit_seen = false;
    std::vector<std::pair<std::string, std::string>> mirrors; // field name -> mirror state name
    std::vector<std::string> mirror_numeric;                  // mirror states read as numbers
    // Output of the JSX rewrite: the fields in order with their final seeds.
    std::vector<FieldSpec> fields;
    bool failed = false;
    FormsEdits* edits = nullptr; // set by the codemod; null when compiling
};

[[nodiscard]] ExprPtr make_event_arrow(std::string body_setter, std::string_view kind,
                                       const Span& span);
[[nodiscard]] std::string mirror_name(std::string_view field);
[[nodiscard]] std::string mirror_setter(std::string_view state);
[[nodiscard]] std::string mirror_handler(std::string_view state);
// `const <name> = (e: TextChangeEvent) => <setter>(<read of e.value>);` as a component statement.
[[nodiscard]] Statement make_handler_statement(std::string name, std::string setter,
                                               std::string_view kind, const Span& span);

// Replaces `data.x` reads in a submit handler arrow with its mirror state reads and drops the
// `data` parameter (shim_forms.cpp). Records the mirrors in `context`.
void rewrite_data_reads(Expr& arrow, FormContext& context);

inline constexpr const char* kResetValuesState = "tsrFormResetValues";
inline constexpr const char* kResetValuesSetter = "setTsrFormResetValues";
inline constexpr const char* kValidateKeyState = "tsrFormValidateKey";
inline constexpr const char* kValidateKeySetter = "setTsrFormValidateKey";

// The per-field counter state `trigger("x")` bumps.
[[nodiscard]] std::string trigger_name(std::string_view field);
// The mirror state of `field`, added to `context` when it has none yet.
std::string add_mirror(FormContext& context, const std::string& field);
// A read of the field's mirror, typed by its schema, defaults or checkbox widget; records the
// codemod edit for the read at `at`.
[[nodiscard]] ExprPtr read_mirror(FormContext& context, const std::string& field, const Span& at);
// `reset`, `setValue`, `trigger` and `useWatch` (shim_forms_actions.cpp).
void rewrite_form_actions(ModuleItem& item, FormContext& context);

// The controls a registered field can wrap (shim_forms_widgets.cpp).
enum class WidgetKind : std::uint8_t { Text, Checkbox, Select, Other };
[[nodiscard]] WidgetKind widget_kind(const JsxNode& node);
void scan_checkboxes(ModuleItem& item, FormContext& context);
// The rules a `register(name, options)` / Controller `rules` object carries, added to `spec`.
void read_rule_options(const Expr& options, FieldSpec& spec, const std::string& name,
                       DiagnosticSink& sink);
// Makes `widget` a controlled view of the field's mirror; returns the codemod's attribute text.
std::string bind_widget(JsxNode& widget, const std::string& field, WidgetKind kind,
                        FormContext& context);

// Replaces the `watch("x")` and `getValues("x")` reads of `item` with the field's mirror state
// (shim_forms_data.cpp). Records the mirrors in `context`.
void rewrite_field_reads(ModuleItem& item, FormContext& context);

// The text the codemod writes for the pieces the shim synthesizes (shim_forms_text.cpp).
[[nodiscard]] std::string js_string(std::string_view text);
[[nodiscard]] std::string handler_text(std::string_view name, std::string_view setter,
                                       std::string_view kind);
[[nodiscard]] std::string state_text(std::string_view state, std::string_view setter,
                                     std::string_view type, std::string_view initial);
[[nodiscard]] std::string field_open_text(const FieldSpec& spec,
                                          std::string_view mirror_handler_name,
                                          std::string_view form_value, std::string_view trigger);
[[nodiscard]] std::string form_attrs_text(const FormContext& context,
                                          const std::vector<std::string>& seeds);
// `outer` of `source` with the `cuts` removed (and the blanks before each cut).
[[nodiscard]] std::string cut_text(std::string_view source, const Span& outer,
                                   std::vector<Span> cuts);
// The span of a statement widened over the `;` that follows it.
[[nodiscard]] Span with_semicolon(std::string_view source, const Span& span);
// The same widened over the line break after it, for a deleted statement.
[[nodiscard]] Span with_line(std::string_view source, const Span& span);
// Applies non-overlapping edits; nullopt when two overlap.
[[nodiscard]] std::optional<std::string>
apply_edits(std::string_view source, std::vector<TextEdit> edits, std::string* why = nullptr);

// Rewrites the returned JSX of `item` (shim_forms_jsx.cpp). False after an error.
bool rewrite_form_jsx(ModuleItem& item, FormContext& context);

} // namespace forms
} // namespace tessera::compiler::jsx::shim

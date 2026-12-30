// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <vector>

// Controlled TextInput/TextArea emission (docs/design/compiler.md section 11).
namespace tessera::compiler::codegen::internal {

// One controlled text field: `value`/`defaultValue` seeds PaintData text and the generated
// onChange handler is bound through the typed TextChange adapter from text_input_runtime.hpp.
struct ControlledInput {
    unsigned ordinal = 0;
    const ir::Expr* value = nullptr;
    std::string value_member;   // `text_node_N_` (dynamic value) or empty for a static literal
    std::string editor_member;  // `input_N_editor_`
    std::string runtime_member; // `input_N_runtime_`
    std::string binding_member; // `input_N_change_binding_`
    std::string adapter;        // `text_change_adapter_N`
    std::string method;         // generated handler/binding method called with the payload
    bool dynamic = false;       // value is an interpolation handled by apply_state()
    // A dynamic `value` (not `defaultValue`) with a change handler: after the handler the field
    // goes back to whatever the value is, so an edit the handler did not accept is undone.
    bool resync = false;
    bool multiline = false;       // a `TextArea`: Enter inserts a line break
    bool submit_on_enter = false; // an `onSubmit` on a single-line field (issue #1246)
    std::string read_only_cpp;   // C++ bool expression of `readOnly`, empty when the prop is absent
    std::string secure_cpp;      // C++ bool expression of `secure` (issue #1327), empty when absent
    std::string placeholder_cpp; // C++ expression of `placeholder`, empty when the prop is absent
    bool read_only_static = false; // read_only_cpp is a literal, applied once at wiring
    bool secure_static = false;    // secure_cpp is a literal, applied once at wiring
    // A TextArea's `rows`/`wrap` (issue #1252): the visible line count and soft-wrap mode. Absent
    // or default values emit nothing, so a field that never names them keeps its current paint.
    std::string rows_cpp;          // C++ expression of `rows`, empty when the prop is absent
    std::int64_t rows_literal = 0; // literal `rows` clamped to >= 1; 0 = not a literal
    bool rows_static = false;      // rows_cpp is a literal: applied once at wiring (see .cpp)
    // The text of the `rows` min-height (`4em`). An inline text declaration borrows its value, so
    // the component owns the string the node points at; a temporary would dangle.
    std::string rows_style_member; // `input_N_rows_style_`, empty when `rows` is absent
    bool wrap_none = false;        // `wrap="none"`: no soft wrap, lines scroll instead
    bool wrap_present = false;     // the `wrap` prop was given at all (even the default "word")
};

// Reads the props every text field takes, bound to a form or not (`readOnly`, `secure`,
// `placeholder`, a TextArea's `rows`/`wrap`, `onSubmit`), into `input`. `input.ordinal` and
// `input.multiline` are the caller's.
[[nodiscard]] bool describe_text_field(const ir::Node& node, const ir::Component& component,
                                       ControlledInput& input, std::string& error);

// Re-applies the state-driven ones (and the placeholder) from a member function of the component.
// `node_member` names the field's node pointer, used by a forwarded `rows`.
void emit_controlled_settings_apply(CppWriter& writer, const ControlledInput& input,
                                    const std::string& node_member);

[[nodiscard]] bool collect_controlled_inputs(const ir::Node& node, const ir::Component& component,
                                             std::span<const ir::RecordType> records,
                                             const std::vector<const ir::Binding*>& bindings,
                                             unsigned& ordinal,
                                             std::vector<ControlledInput>& inputs,
                                             std::string& error);

void emit_controlled_fields(CppWriter& writer, const std::vector<ControlledInput>& inputs);

void emit_controlled_adapters(CppWriter& writer, std::string_view component_name,
                              const std::vector<ControlledInput>& inputs);

// Emits the runtime wiring for one node (after the node's event bindings).
void emit_controlled_wiring(CppWriter& writer, const std::string& variable,
                            const ControlledInput& input);

// Emits the editor-buffer sync after apply_state's text blocks.
void emit_controlled_apply(CppWriter& writer, const std::vector<ControlledInput>& inputs);

// Emits the editor/change-count accessors used by the integration demo and tests.
void emit_controlled_accessors(CppWriter& writer, const ir::Component& component,
                               const std::vector<ControlledInput>& inputs);

} // namespace tessera::compiler::codegen::internal

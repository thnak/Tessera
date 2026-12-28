// SPDX-License-Identifier: MIT

// Controlled TextInput/TextArea emission: value -> PaintData + editor buffer, typed onChange.

#include "emit_controlled.hpp"
#include "emit_events.hpp"
#include "expr/emit_expr.hpp"
#include "expr/value_ops.hpp"
#include "plan/emit_dynamic_collect.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// Slots bind_text_input_events takes: Text, EditText, three composition events and KeyDown.
constexpr std::size_t kTextInputBindingSlots = 6;
// Mirrors tessera::ui::kMaxEventBindings (node_metadata.hpp); the compiler does not link the scene.
constexpr std::size_t kNodeBindingSlots = 8;

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

const ir::Handler* find_handler(const ir::Component& component, std::string_view id) {
    for (const ir::Handler& handler : component.handlers) {
        if (handler.id == id) {
            return &handler;
        }
    }
    return nullptr;
}

const ir::Binding* find_binding(const std::vector<const ir::Binding*>& bindings,
                                std::string_view id) {
    for (const ir::Binding* binding : bindings) {
        if (binding->id == id) {
            return binding;
        }
    }
    return nullptr;
}

const ir::Expr* prop_of(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

std::string suffix(std::string_view prefix, unsigned ordinal) {
    return std::string(prefix) + std::to_string(ordinal) + "_";
}

bool any_resync(const std::vector<ControlledInput>& inputs) {
    return std::any_of(inputs.begin(), inputs.end(),
                       [](const ControlledInput& input) { return input.resync; });
}

} // namespace

bool collect_controlled_inputs(const ir::Node& node, const ir::Component& component,
                               std::span<const ir::RecordType> records,
                               const std::vector<const ir::Binding*>& bindings, unsigned& ordinal,
                               std::vector<ControlledInput>& inputs, std::string& error) {
    ++ordinal;
    const bool text_field =
        node.kind == ir::NodeKind::TextInput || node.kind == ir::NodeKind::TextArea;
    if (text_field) {
        const ir::Expr* value = prop_of(node, "value");
        if (value == nullptr) {
            value = prop_of(node, "defaultValue");
        }
        if (value != nullptr) {
            ControlledInput input;
            input.ordinal = ordinal;
            input.value = value;
            input.multiline = node.kind == ir::NodeKind::TextArea;
            // A single-line field with `onSubmit` submits on Enter (issue #1246); a TextArea keeps
            // Enter for the line break, the web's default.
            input.submit_on_enter = !input.multiline && node.events.contains("onSubmit");
            input.dynamic = !static_text_value(value).has_value();
            input.value_member = "text_node_" + std::to_string(ordinal) + "_value_";
            input.editor_member = suffix("input_", ordinal) + "editor_";
            input.runtime_member = suffix("input_", ordinal) + "runtime_";
            input.binding_member = suffix("input_", ordinal) + "change_binding_";
            input.adapter = "text_change_adapter_" + std::to_string(ordinal);
            if (const ir::Expr* read_only = prop_of(node, "readOnly")) {
                // Static literals are applied once at wiring; anything else is re-read by every
                // apply_state() so a state-driven flag follows the component.
                const ExprEmission emitted = emit_expr(*read_only, component);
                if (!emitted.error.empty()) {
                    return fail(error, "the `readOnly` of `" + node.id + "`: " + emitted.error);
                }
                input.read_only_cpp = emitted.text;
                input.read_only_static = read_only->kind == ir::ExprKind::Literal;
            }
            if (const ir::Expr* secure = prop_of(node, "secure")) {
                // Issue #1327: a secure field offers neither Copy nor Cut. The flag rides the
                // same static/dynamic split as `readOnly` above.
                const ExprEmission emitted = emit_expr(*secure, component);
                if (!emitted.error.empty()) {
                    return fail(error, "the `secure` of `" + node.id + "`: " + emitted.error);
                }
                input.secure_cpp = emitted.text;
                input.secure_static = secure->kind == ir::ExprKind::Literal;
            }
            if (const ir::Expr* placeholder = prop_of(node, "placeholder")) {
                // Re-read by every apply_state() (a state-driven hint follows the component); the
                // runtime paints it only while the field is empty (issue #1101).
                const ExprEmission emitted = emit_expr(*placeholder, component);
                if (!emitted.error.empty()) {
                    return fail(error, "the `placeholder` of `" + node.id + "`: " + emitted.error);
                }
                input.placeholder_cpp = emitted.text;
            }
            if (input.multiline) {
                // `rows`/`wrap` (issue #1252): the schema validates both props but codegen used to
                // drop them, so a TextArea always sized itself by its class. `wrap` is
                // literal-only in the schema; `rows` may be an expression (TextAreaField forwards
                // its own prop), kept as generated C++ and applied once at wiring the same way a
                // literal `readOnly` is.
                if (const ir::Expr* rows = prop_of(node, "rows")) {
                    const ExprEmission emitted = emit_expr(*rows, component);
                    if (!emitted.error.empty()) {
                        return fail(error, "the `rows` of `" + node.id + "`: " + emitted.error);
                    }
                    input.rows_cpp = emitted.text;
                    input.rows_style_member = suffix("input_", ordinal) + "rows_style_";
                    if (const auto* count = std::get_if<std::int64_t>(&rows->literal)) {
                        input.rows_literal = *count < 1 ? 1 : *count;
                    }
                    // A non-literal `rows` cannot ride the one-shot wiring: at build() time the
                    // forwarded prop still holds the component's own default (the parent's
                    // apply_props lands in the child's first scheduled update), so the box would
                    // size to the default forever. Re-apply it in every apply_state() like a
                    // dynamic `readOnly`, and let the wiring emit only the literal form.
                    input.rows_static = rows->kind == ir::ExprKind::Literal;
                }
                if (const ir::Expr* wrap = prop_of(node, "wrap")) {
                    input.wrap_present = true;
                    if (const auto* mode = std::get_if<std::string>(&wrap->literal)) {
                        input.wrap_none = *mode == "none";
                    }
                }
            }
            if (!printable_text_expression(*value, component, records)) {
                return fail(error, "the `value` of `" + node.id +
                                       "` has no printable text type for a controlled field");
            }
            const auto on_change = node.events.find("onChange");
            if (on_change != node.events.end()) {
                const std::vector<ir::Param>* params = nullptr;
                if (on_change->second.rfind("handler::", 0) == 0) {
                    const ir::Handler* handler = find_handler(component, on_change->second);
                    if (handler == nullptr) {
                        return fail(error,
                                    "onChange names unknown handler `" + on_change->second + "`");
                    }
                    params = &handler->params;
                    input.method = method_name(handler->id);
                } else if (on_change->second.rfind("bind::", 0) == 0) {
                    const ir::Binding* binding = find_binding(bindings, on_change->second);
                    if (binding == nullptr) {
                        return fail(error,
                                    "onChange names unknown binding `" + on_change->second + "`");
                    }
                    params = &binding->params;
                    input.method = binding->region;
                } else {
                    return fail(error, "onChange names neither a handler nor a binding");
                }
                input.resync = input.dynamic && prop_of(node, "value") != nullptr;
                if (params->empty() || params->front().type != "TextChangeEvent") {
                    return fail(error, "onChange of `" + node.id +
                                           "` must bind a TextChangeEvent payload; the runtime "
                                           "change adapter is the only supported form");
                }
            }
            // The editor consumes six of the node's eight event-binding slots
            // (bind_text_input_events) and the TextChange handler a seventh, so the remaining
            // JSX events must fit in what is left; a dropped binding would be silent otherwise.
            const std::size_t other_events =
                node.events.size() - (node.events.contains("onChange") ? 1u : 0u);
            const std::size_t free_slots = kNodeBindingSlots - kTextInputBindingSlots -
                                           (node.events.contains("onChange") ? 1u : 0u);
            if (other_events > free_slots) {
                return fail(error, "the controlled field `" + node.id + "` binds " +
                                       std::to_string(other_events) +
                                       " event(s) besides onChange but only " +
                                       std::to_string(free_slots) +
                                       " event-binding slot(s) are free (the text editor uses " +
                                       std::to_string(kTextInputBindingSlots) +
                                       "); move the extra handlers to a wrapping element");
            }
            inputs.push_back(std::move(input));
        }
    }
    for (const ir::Node& child : node.children) {
        if (!collect_controlled_inputs(child, component, records, bindings, ordinal, inputs,
                                       error)) {
            return false;
        }
    }
    // A controlled field inside a virtual item template is rejected by the plan; the recursion
    // keeps the pre-order ordinals of the nodes after the collection aligned.
    if (node.item_template && !collect_controlled_inputs(*node.item_template, component, records,
                                                         bindings, ordinal, inputs, error)) {
        return false;
    }
    return true;
}

void emit_controlled_fields(CppWriter& writer, const std::vector<ControlledInput>& inputs) {
    if (inputs.empty()) {
        return;
    }
    for (const ControlledInput& input : inputs) {
        writer.line("// Controlled text field: value -> PaintData, committed edits -> onChange.");
        writer.line("tessera::ui::text::EditController " + input.editor_member + ";");
        writer.line("tessera::ui::text::TextInputRuntime " + input.runtime_member + "{" +
                    input.editor_member + "};");
        writer.line("tessera::ui::TextChangeBinding " + input.binding_member + ";");
        if (!input.rows_style_member.empty()) {
            writer.line("std::string " + input.rows_style_member + ";");
        }
    }
    writer.line("");
    writer.line("// The generated editor of the Nth controlled field (decoration/tests).");
    writer.line("[[nodiscard]] std::size_t text_input_count() const {");
    ++writer.indent;
    writer.line("return " + std::to_string(inputs.size()) + "u;");
    --writer.indent;
    writer.line("}");
    writer.line("[[nodiscard]] tessera::ui::text::EditController& text_input_editor(std::size_t "
                "index);");
    writer.line("[[nodiscard]] std::size_t text_input_change_events(std::size_t index) const;");
    if (any_resync(inputs)) {
        writer.line("// Puts the controlled fields back on their values once updates settle.");
        writer.line("void resync_text_inputs();");
    }
}

void emit_controlled_adapters(CppWriter& writer, std::string_view component_name,
                              const std::vector<ControlledInput>& inputs) {
    if (inputs.empty()) {
        return;
    }
    writer.open("namespace");
    for (const ControlledInput& input : inputs) {
        if (input.method.empty()) {
            continue;
        }
        writer.open("void " + input.adapter +
                    "(void* context, const tessera::ui::TextChangeEvent& event)");
        writer.line("auto* component = static_cast<" + std::string(component_name) +
                    "*>(context);");
        writer.line("component->" + input.method + "(event);");
        if (input.resync) {
            writer.line("component->resync_text_inputs();");
        }
        writer.close("");
    }
    writer.close("");
    writer.line("");
}

void emit_controlled_wiring(CppWriter& writer, const std::string& variable,
                            const ControlledInput& input) {
    if (input.multiline) {
        // The controller edits single-line unless told otherwise, so a TextArea needs this for
        // Enter to insert a line break (EditCommand::InsertNewline).
        writer.line("this->" + input.editor_member + ".set_multiline(true);");
    }
    if (input.submit_on_enter) {
        // Enter dispatches `TextSubmit` before the editor sees it, so an enclosing listener can
        // consume it (issue #1246).
        writer.line("this->" + input.runtime_member + ".set_submit_on_enter(true);");
    }
    if (input.read_only_static) {
        writer.line("this->" + input.editor_member + ".set_read_only(" + input.read_only_cpp +
                    ");");
    }
    if (input.secure_static) {
        writer.line("this->" + input.editor_member + ".set_secure(" + input.secure_cpp + ");");
    }
    if (!input.rows_cpp.empty() && input.rows_static) {
        // `rows` (issue #1252): the visible line count as an inline min-height. Layout parses a
        // single number+unit (no `calc()`), so the count rides in `em` of the field's own font,
        // 1.2em per line (`line-height: normal`). A text field is content-box, so padding and
        // border add on top of it, as in Chrome (issue #606). A literal is
        // applied once at wiring; a forwarded prop (TextAreaField's `rows`) reads the component
        // default at build time, so `emit_controlled_apply` re-applies it every apply_state().
        writer.line("this->" + input.rows_style_member +
                    " = std::to_string(std::max<std::int64_t>(" + input.rows_cpp +
                    ", 1) * 12 / 10) + \".\" + std::to_string(std::max<std::int64_t>(" +
                    input.rows_cpp + ", 1) * 12 % 10) + \"em\";");
        writer.line(variable +
                    "->set_inline_style(tessera::ui::style::PropertyId::MinHeight, this->" +
                    input.rows_style_member + ");");
    }
    writer.line("this->" + input.runtime_member + ".attach(" + variable + ".get());");
    writer.line("tessera::ui::text::bind_text_input_events(*" + variable + ", this->" +
                input.runtime_member + ");");
    if (!input.method.empty()) {
        writer.line("this->" + input.binding_member + ".handler = &" + input.adapter + ";");
        writer.line("this->" + input.binding_member + ".context = this;");
        writer.line("tessera::ui::bind_text_change(*" + variable + ", this->" +
                    input.binding_member + ");");
    }
}

void emit_controlled_apply(CppWriter& writer, const std::vector<ControlledInput>& inputs) {
    for (const ControlledInput& input : inputs) {
        if (!input.read_only_cpp.empty() && !input.read_only_static) {
            writer.line(input.editor_member + ".set_read_only(" + input.read_only_cpp + ");");
        }
        if (!input.secure_cpp.empty() && !input.secure_static) {
            writer.line(input.editor_member + ".set_secure(" + input.secure_cpp + ");");
        }
        if (!input.placeholder_cpp.empty()) {
            writer.line(input.runtime_member + ".set_placeholder(" + input.placeholder_cpp + ");");
        }
        if (!input.rows_cpp.empty() && !input.rows_static) {
            // The forwarded-prop `rows` (see collect): re-read the expression and restyle the
            // stored node (`text_node_N_`, the value member minus its `_value_` suffix).
            const std::string node_member =
                input.value_member.substr(0, input.value_member.size() -
                                                 std::string("_value_").size()) +
                "_";
            writer.open("if (" + node_member + " != nullptr)");
            writer.line(input.rows_style_member + " = std::to_string(std::max<std::int64_t>(" +
                        input.rows_cpp +
                        ", 1) * 12 / 10) + \".\" + std::to_string(std::max<std::int64_t>(" +
                        input.rows_cpp + ", 1) * 12 % 10) + \"em\";");
            writer.line(node_member +
                        "->set_inline_style(tessera::ui::style::PropertyId::MinHeight, " +
                        input.rows_style_member + ");");
            writer.close("");
        }
        if (!input.dynamic) {
            continue;
        }
        writer.open("if (" + input.editor_member + ".buffer().text() != " + input.value_member +
                    ")");
        ++writer.indent;
        writer.line(input.editor_member + ".set_text(" + input.value_member + ");");
        --writer.indent;
        writer.close("");
    }
    // The PaintData rebuild above drops the caret/selection decoration; re-publish it from the
    // controller so a focused field keeps its caret across state updates.
    for (const ControlledInput& input : inputs) {
        writer.line("this->" + input.runtime_member + ".publish_decoration();");
    }
}

void emit_controlled_accessors(CppWriter& writer, const ir::Component& component,
                               const std::vector<ControlledInput>& inputs) {
    if (inputs.empty()) {
        return;
    }
    writer.open("tessera::ui::text::EditController& " + component.name +
                "::text_input_editor(std::size_t index)");
    writer.line("switch (index) {");
    ++writer.indent;
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        writer.line("case " + std::to_string(i) + "u:");
        ++writer.indent;
        writer.line("return " + inputs[i].editor_member + ";");
        --writer.indent;
    }
    --writer.indent;
    writer.line("}");
    writer.line("return " + inputs.front().editor_member + ";");
    writer.close("");
    writer.line("");
    writer.open("std::size_t " + component.name +
                "::text_input_change_events(std::size_t index) const");
    writer.line("switch (index) {");
    ++writer.indent;
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        writer.line("case " + std::to_string(i) + "u:");
        ++writer.indent;
        writer.line("return " + inputs[i].runtime_member + ".change_events();");
        --writer.indent;
    }
    --writer.indent;
    writer.line("}");
    writer.line("return " + inputs.front().runtime_member + ".change_events();");
    writer.close("");
    writer.line("");
    if (any_resync(inputs)) {
        writer.open("void " + component.name + "::resync_text_inputs()");
        writer.line("update_ticket_.after_flush([](void* context) {");
        ++writer.indent;
        writer.line("static_cast<" + component.name + "*>(context)->apply_state();");
        --writer.indent;
        writer.line("});");
        writer.close("");
        writer.line("");
    }
}

} // namespace tessera::compiler::codegen::internal

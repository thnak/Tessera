// SPDX-License-Identifier: MIT

// Props of a per-item component instance (docs/design/compiler-node-state.md section 3). The static
// path emits everything into the caller struct (`apply_props()`); an instance inside a list
// template lives in the keyed item record, so its props are emitted against that record instead:
// the initial values when the item is built, and the hash-guarded refresh the per-item content pass
// runs.

#include "core/emit_common.hpp"
#include "emit_props.hpp"
#include "events/emit_handler_captures.hpp"
#include "expr/emit_expr.hpp"
#include "expr/value_ops.hpp"
#include "hooks/emit_call_prop.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

// Issue #1239: the capture values a per-item callback lambda passes and hashes. A record loop
// item the handler reads only through dotted leaves expands to one value per leaf (`n.id` ->
// the item local plus `.id`); every other capture keeps its loop-name value. The bound handler
// is found through the instance's callback member name (`handler_<n>`): `binding.callback`
// records it, and the handler id is its dotted form. Returns the values in capture order, or
// fails when a capture is not a loop local of the template.
struct CallbackCaptureValue {
    std::string read;     // the C++ read of the captured value (`n.id`, `i`)
    std::string ir_type;  // its IR type (`int`, `optional<string>`, `list<string>`)
    bool is_leaf = false; // true for a field-granular leaf of a record item (#1239)
};

bool capturing_callback_values(const ir::Component& owner, const PropBinding& binding,
                               const LocalBindings& locals, std::span<const ir::RecordType> records,
                               std::vector<CallbackCaptureValue>& values, bool& field_captures,
                               std::string& error) {
    values.clear();
    field_captures = false;
    const ir::Handler* handler = nullptr;
    // The binding's callback is the generated handler method name; the IR handler id is
    // `handler::<n>` for `handler_<n>`. Recover it by matching the method name.
    for (const ir::Handler& candidate : owner.handlers) {
        if (method_name(candidate.id) == binding.callback) {
            handler = &candidate;
            break;
        }
    }
    for (const std::string& name : binding.captures) {
        const LocalBinding* local = find_local(locals, name);
        if (local != nullptr) {
            // A scalar, index, or whole-record capture: the loop local's own C++ form. A record
            // item the handler reads only as dotted leaves still arrives here as the whole name;
            // expand it below.
            const bool is_record_item = [&] {
                for (const ir::RecordType& record : records) {
                    if (record.name == local->ir_type) {
                        return true;
                    }
                }
                return false;
            }();
            if (is_record_item && handler != nullptr) {
                const std::vector<std::string> reads = handler_dotted_reads(*handler, name);
                bool expand = !reads.empty();
                for (const std::string& read : reads) {
                    if (read == name ||
                        handler_leaf_ir_type(records, local->ir_type, read).empty()) {
                        expand = false;
                        break;
                    }
                }
                if (expand) {
                    field_captures = true;
                    for (const std::string& read : reads) {
                        const std::string root = read.substr(0, read.find('.'));
                        const LocalBinding* root_local = find_local(locals, root);
                        if (root_local == nullptr) {
                            return fail(error, "callback prop `" + binding.name + "` reads `" +
                                                   read +
                                                   "`, which is not a loop name of its list "
                                                   "template");
                        }
                        values.push_back({root_local->cpp + read.substr(root.size()),
                                          handler_leaf_ir_type(records, local->ir_type, read),
                                          true});
                    }
                    continue;
                }
            }
            values.push_back({local->cpp, local->ir_type, false});
            continue;
        }
        // A dotted leaf path carried directly (`n.id`): read it off its root local.
        const std::size_t dot = name.find('.');
        if (dot != std::string_view::npos) {
            const LocalBinding* root_local = find_local(locals, name.substr(0, dot));
            if (root_local != nullptr) {
                values.push_back({root_local->cpp + name.substr(dot),
                                  handler_leaf_ir_type(records, root_local->ir_type, name), true});
                field_captures = true;
                continue;
            }
        }
        return fail(error, "callback prop `" + binding.name + "` reads `" + name +
                               "`, which is not a loop name of its list template");
    }
    return true;
}

// Issue #1239: folds one captured leaf value (by IR type and C++ read) into `hash_var`, the
// rebind guard of a field-capturing callback. The shapes follow `emit_record_hash.cpp`: an
// optional folds presence then value, a list folds length then elements, a string folds as a
// view, a nested record folds its `hash_value`, and a scalar folds directly. Returns false with
// `error` set for a type with no hash form.
bool emit_one_leaf_hash(CppWriter& writer, const std::string& hash_var, std::string_view ir_type,
                        const std::string& read, std::span<const ir::RecordType> records, int depth,
                        std::string& error) {
    const auto inner_of = [](std::string_view type, std::string_view wrapper) -> std::string_view {
        if (type.size() > wrapper.size() + 1 && type.rfind(wrapper, 0) == 0 && type.back() == '>') {
            return type.substr(wrapper.size(), type.size() - wrapper.size() - 1);
        }
        return {};
    };
    if (const std::string_view element = inner_of(ir_type, "list<"); !element.empty()) {
        writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var +
                    ", static_cast<std::int64_t>(" + read + ".size()));");
        const std::string item = "tessera_leaf_item_" + std::to_string(depth);
        writer.open("for (const auto& " + item + " : " + read + ")");
        const bool ok =
            emit_one_leaf_hash(writer, hash_var, element, item, records, depth + 1, error);
        writer.close("");
        return ok;
    }
    if (const std::string_view element = inner_of(ir_type, "optional<"); !element.empty()) {
        writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var + ", " + read +
                    ".has_value());");
        writer.open("if (" + read + ".has_value())");
        const std::string held =
            inner_of(element, "list<").empty() ? "*" + read : "(*" + read + ")";
        const bool ok = emit_one_leaf_hash(writer, hash_var, element, held, records, depth, error);
        writer.close("");
        return ok;
    }
    for (const ir::RecordType& record : records) {
        if (record.name == ir_type) {
            writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var +
                        ", static_cast<std::int64_t>(hash_value(" + read + ")));");
            return true;
        }
    }
    if (ir_type == "string" || ir_type == "color") {
        writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var + ", std::string_view(" +
                    read + "));");
        return true;
    }
    if (ir_type == "bool" || ir_type == "int" || ir::is_floating_type(ir_type) ||
        ir_type == "length") {
        writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var + ", " + read + ");");
        return true;
    }
    error = "TESSERA_CODEGEN_UNSUPPORTED: the captured field type `" + std::string(ir_type) +
            "` has no hash form";
    return false;
}

std::string_view list_element(std::string_view type) {
    if (type.size() > 6 && type.rfind("list<", 0) == 0 && type.back() == '>') {
        return type.substr(5, type.size() - 6);
    }
    return {};
}

bool is_string_type(std::string_view type) {
    return type == "string" || type == "color";
}

// The C++ text of one prop value, with the loop locals of the item template in scope. An array
// literal is emitted as a braced list (`emit_expr` rejects one outside an initializer position).
bool emit_value_text(std::string_view field, const PropBinding& binding, const ir::Component& owner,
                     const LocalBindings& locals, ExprEmission& out, std::string& error) {
    (void)field;
    if (binding.value->kind != ir::ExprKind::Array) {
        out = emit_expr(*binding.value, owner, locals);
        if (!out.error.empty()) {
            return fail(error, out.error);
        }
        return true;
    }
    std::string text = "{";
    for (const ir::ExprPtr& item : binding.value->operands) {
        if (!item) {
            return fail(error, "prop `" + binding.name + "` has an empty list element");
        }
        const ExprEmission element = emit_expr(*item, owner, locals);
        if (!element.error.empty()) {
            return fail(error, element.error);
        }
        if (text.size() > 1) {
            text += ", ";
        }
        text += element.text;
    }
    text += "}";
    out.text = std::move(text);
    out.error.clear();
    return true;
}

// The hash statements for one per-item value prop, when the value has an allocation-free hash form:
// a printable scalar, or a list read from a local reference. Returns false when the value cannot be
// hashed this way; the caller then assigns it unguarded.
bool emit_item_value_hash(CppWriter& writer, const PropBinding& binding, const std::string& value,
                          const std::string& hash_var, const std::vector<std::string>& elements) {
    const std::string_view element = list_element(binding.type);
    if (element.empty()) {
        if (is_string_type(binding.type)) {
            writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var +
                        ", std::string_view(" + value + "));");
        } else {
            writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var + ", " + value + ");");
        }
        return true;
    }
    if (binding.value->kind == ir::ExprKind::Array) {
        // A list literal of per-item values (`[entry]`): hash the length and each element, so an
        // unchanged item neither copies the list nor schedules its child (ADR-056 decision 3).
        writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var +
                    ", static_cast<std::int64_t>(" + std::to_string(elements.size()) + "));");
        for (const std::string& text : elements) {
            if (is_string_type(element)) {
                writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var +
                            ", std::string_view(" + text + "));");
            } else {
                writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var + ", " + text +
                            ");");
            }
        }
        return true;
    }
    if (binding.value->kind != ir::ExprKind::Ref) {
        return false;
    }
    writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var +
                ", static_cast<std::int64_t>(" + value + ".size()));");
    writer.open("for (const auto& tessera_item_value : " + value + ")");
    if (is_string_type(element)) {
        writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var +
                    ", std::string_view(tessera_item_value));");
    } else {
        writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var +
                    ", tessera_item_value);");
    }
    writer.close("");
    return true;
}

// The statements binding a callback prop whose handler reads loop names (issue #1196). The lambda
// holds copies of the values, so a reorder or an item change has to rebind it: the refresh pass
// hashes the captured values (the guard member sits in the item record) and rebinds on a change.
bool emit_capturing_callback(CppWriter& writer, const ir::Component& owner,
                             const ComponentInstance& instance, const PropBinding& binding,
                             std::string_view record, const std::string& member,
                             const LocalBindings& locals, bool initial,
                             std::span<const ir::RecordType> records, std::string& error) {
    std::vector<CallbackCaptureValue> captures;
    bool field_captures = false;
    if (!capturing_callback_values(owner, binding, locals, records, captures, field_captures,
                                   error)) {
        return false;
    }
    std::vector<std::string> values;
    for (const CallbackCaptureValue& capture : captures) {
        values.push_back(capture.read);
    }
    if (initial) {
        return emit_callback_lambda(writer, member, binding, error, values);
    }
    const std::string hash_var =
        "item_cb_" + std::to_string(instance.ordinal) + "_" + binding.name + "_hash";
    const std::string hash_member =
        std::string(record) + "." + prop_guard_member(instance.ordinal, binding.name);
    writer.line("std::uint64_t " + hash_var + " = tessera::ui::kEffectHashSeed;");
    // Issue #1239: the rebind guard hashes exactly the captured values. A field capture hashes
    // each leaf (`n.id`, `n.meta.id`, an optional leaf, a list leaf) with the value-ops spelling;
    // a whole-record capture hashes the record with its generated field-wise `hash_value`, which
    // covers nested, optional and list members recursively. A scalar/index capture keeps the
    // value-ops hash of its loop name.
    if (field_captures) {
        // Hash each captured leaf by its IR type: an optional folds presence plus value, a
        // list folds length plus elements, a nested record folds its `hash_value`.
        for (const CallbackCaptureValue& capture : captures) {
            if (!capture.is_leaf) {
                continue;
            }
            if (!emit_one_leaf_hash(writer, hash_var, capture.ir_type, capture.read, records, 0,
                                    error)) {
                return false;
            }
        }
        // A non-leaf capture alongside leaves (the index) hashes by its loop name.
        for (const CallbackCaptureValue& capture : captures) {
            if (capture.is_leaf) {
                continue;
            }
            const std::size_t slot = static_cast<std::size_t>(&capture - captures.data());
            const ir::ExprPtr reference = ir::make_ref(binding.captures[slot]);
            if (!emit_value_ops(writer, *reference, owner, records, locals, hash_var, "", error)) {
                return false;
            }
        }
    } else {
        for (const std::string& name : binding.captures) {
            const LocalBinding* local = find_local(locals, name);
            const ir::RecordType* record_type = nullptr;
            for (const ir::RecordType& candidate : records) {
                if (local != nullptr && candidate.name == local->ir_type) {
                    record_type = &candidate;
                }
            }
            if (record_type == nullptr) {
                const ir::ExprPtr reference = ir::make_ref(name);
                if (!emit_value_ops(writer, *reference, owner, records, locals, hash_var, "",
                                    error)) {
                    return false;
                }
                continue;
            }
            // Whole-record capture: the record's generated field-wise hash (ADR-051) is the
            // guard, the same value `hash_value` folds for a record prop.
            writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var +
                        ", static_cast<std::int64_t>(hash_value(" +
                        (local != nullptr ? local->cpp : name) + ")));");
        }
    }
    writer.open("if (" + hash_var + " != " + hash_member + ")");
    writer.line(hash_member + " = " + hash_var + ";");
    if (!emit_callback_lambda(writer, member, binding, error, values)) {
        return false;
    }
    writer.close("");
    return true;
}

} // namespace

bool emit_item_instance_props(CppWriter& writer, const ir::Component& owner,
                              const ComponentInstance& instance, std::string_view record,
                              std::string_view field, const LocalBindings& locals, bool initial,
                              std::string& error, std::span<const ir::RecordType> records) {
    for (const PropBinding& binding : instance.props) {
        const std::string member = std::string(field) + "->" + member_name("prop::" + binding.name);
        if (binding.is_callback()) {
            if (!binding.captures.empty()) {
                if (!emit_capturing_callback(writer, owner, instance, binding, record, member,
                                             locals, initial, records, error)) {
                    return false;
                }
                continue;
            }
            if (!initial) {
                continue; // the lambda is bound once, when the instance is built
            }
            if (!emit_callback_lambda(writer, member, binding, error)) {
                return false;
            }
            continue;
        }
        ExprEmission value;
        if (!emit_value_text(field, binding, owner, locals, value, error)) {
            return false;
        }
        if (initial) {
            writer.line(member + " = " + value.text + ";");
            continue;
        }
        // ADR-103 / issue #1701: a record-valued prop owns one dirty bit per leaf member in the
        // child's base (declared_cells/cell_bit_ids), never an aggregate `prop::<name>` bit, so
        // the per-item refresh must note every leaf like the static path does
        // (emit_record_instance_prop). The assignment is `==`-guarded (the generated defaulted
        // equality), so an unchanged item neither copies nor wakes the child; the temporary
        // avoids evaluating a side-effect-free but non-trivial initializer twice.
        if (is_record_valued_prop(binding.type, records)) {
            writer.line("{");
            ++writer.indent;
            writer.line("const auto& tessera_next_prop = " + value.text + ";");
            writer.open("if (!(" + member + " == tessera_next_prop))");
            writer.line(member + " = tessera_next_prop;");
            for (const std::string& bit :
                 cell_bit_ids("prop::" + binding.name, binding.type, records)) {
                writer.line(std::string(field) + "->note_dirty(" + instance.type_name +
                            "::" + dirty_bit_name(bit) + ");");
            }
            writer.line(std::string(field) + "->schedule_update();");
            writer.close("");
            --writer.indent;
            writer.line("}");
            continue;
        }
        // Per-item refresh: an unchanged value copies and allocates nothing (the same FNV-1a
        // contract apply_state() uses). The guard lives in the item record, next to the instance.
        // A written prop marks its bit on the child (ADR-056).
        const std::string note = std::string(field) + "->note_dirty(" + instance.type_name +
                                 "::" + dirty_bit_name("prop::" + binding.name) + ");";
        const std::string schedule = std::string(field) + "->schedule_update();";
        CppWriter guard;
        guard.indent = writer.indent;
        const std::string hash_var =
            "item_prop_" + std::to_string(instance.ordinal) + "_" + binding.name + "_hash";
        guard.line("std::uint64_t " + hash_var + " = tessera::ui::kEffectHashSeed;");
        std::vector<std::string> elements;
        if (binding.value->kind == ir::ExprKind::Array) {
            for (const ir::ExprPtr& element : binding.value->operands) {
                elements.push_back(emit_expr(*element, owner, locals).text);
            }
        }
        if (prop_guard(binding.type) == PropGuard::Value &&
            emit_item_value_hash(guard, binding, value.text, hash_var, elements)) {
            const std::string hash_member =
                std::string(record) + "." + prop_guard_member(instance.ordinal, binding.name);
            writer.text += guard.text;
            writer.line("if (" + hash_var + " != " + hash_member + ") {");
            ++writer.indent;
            writer.line(hash_member + " = " + hash_var + ";");
            writer.line(member + " = " + value.text + ";");
            writer.line(note);
            writer.line(schedule);
            --writer.indent;
            writer.line("}");
            continue;
        }
        writer.line(member + " = " + value.text + ";");
        writer.line(note);
        writer.line(schedule);
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal

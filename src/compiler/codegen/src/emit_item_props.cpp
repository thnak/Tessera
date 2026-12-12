// SPDX-License-Identifier: MIT

// Props of a per-item component instance (docs/design/compiler-node-state.md section 3). The static
// path emits everything into the caller struct (`apply_props()`); an instance inside a list
// template lives in the keyed item record, so its props are emitted against that record instead:
// the initial values when the item is built, and the hash-guarded refresh the per-item content pass
// runs.

#include "emit_dirty.hpp"
#include "emit_events.hpp"
#include "emit_props.hpp"
#include "value_ops.hpp"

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
    std::vector<std::string> values;
    for (const std::string& name : binding.captures) {
        const LocalBinding* local = find_local(locals, name);
        if (local == nullptr) {
            return fail(error, "callback prop `" + binding.name + "` reads `" + name +
                                   "`, which is not a loop name of its list template");
        }
        values.push_back(local->cpp);
    }
    if (initial) {
        return emit_callback_lambda(writer, member, binding, error, values);
    }
    const std::string hash_var =
        "item_cb_" + std::to_string(instance.ordinal) + "_" + binding.name + "_hash";
    const std::string hash_member =
        std::string(record) + "." + prop_guard_member(instance.ordinal, binding.name);
    writer.line("std::uint64_t " + hash_var + " = tessera::ui::kEffectHashSeed;");
    for (const std::string& name : binding.captures) {
        // A record loop item has no printable form of its own (issue #1239): hash the fields it
        // can print (scalars and strings), so the lambda rebinds when any of them changes. A
        // nested record, list or optional member is not tracked.
        const LocalBinding* local = find_local(locals, name);
        const ir::RecordType* record_type = nullptr;
        for (const ir::RecordType& candidate : records) {
            if (local != nullptr && candidate.name == local->ir_type) {
                record_type = &candidate;
            }
        }
        if (record_type == nullptr) {
            const ir::ExprPtr reference = ir::make_ref(name);
            if (!emit_value_ops(writer, *reference, owner, records, locals, hash_var, "", error)) {
                return false;
            }
            continue;
        }
        for (const ir::RecordMember& member_field : record_type->members) {
            const ir::ExprPtr reference = ir::make_ref(name + "." + member_field.name);
            if (member_field.optional ||
                !printable_text_expression(*reference, owner, records, locals)) {
                continue;
            }
            if (!emit_value_ops(writer, *reference, owner, records, locals, hash_var, "", error)) {
                return false;
            }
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

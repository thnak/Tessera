// SPDX-License-Identifier: MIT

// ADR-103: how `apply_props()` writes a record-valued prop of a component instance (an object
// literal, a list of them or an optional one). Split from emit_props.cpp, which owns the value and
// callback guards, so each file stays one responsibility.

#include "core/data_driven_scope.hpp"
#include "core/emit_common.hpp"
#include "emit_constant_props.hpp"
#include "emit_props.hpp"

#include <algorithm>
#include <string>

namespace tessera::compiler::codegen::internal {

bool is_record_valued_prop(std::string_view ir_type, std::span<const ir::RecordType> records) {
    for (const std::string_view wrapper : {"list<", "optional<"}) {
        if (ir_type.size() > wrapper.size() + 1 && ir_type.rfind(wrapper, 0) == 0 &&
            ir_type.back() == '>') {
            return is_record_valued_prop(
                ir_type.substr(wrapper.size(), ir_type.size() - wrapper.size() - 1), records);
        }
    }
    return std::any_of(records.begin(), records.end(),
                       [&](const ir::RecordType& record) { return record.name == ir_type; });
}

bool expr_is_constant(const ir::Expr& expr) {
    // A catalog message depends on the locale epoch and a call may read anything, so neither is
    // constant although it can have only literal operands.
    if (expr.kind == ir::ExprKind::Ref || expr.kind == ir::ExprKind::RecordUpdate ||
        expr.kind == ir::ExprKind::Message || expr.kind == ir::ExprKind::Call) {
        return false;
    }
    for (const ir::ExprPtr& operand : expr.operands) {
        if (operand && !expr_is_constant(*operand)) {
            return false;
        }
    }
    for (const ir::RecordField& field : expr.fields) {
        if (field.value && !expr_is_constant(*field.value)) {
            return false;
        }
    }
    // A template keeps its substitutions in `parts`, not in `operands`.
    for (const ir::TemplatePart& part : expr.parts) {
        if (part.expr && !expr_is_constant(*part.expr)) {
            return false;
        }
    }
    return true;
}

void emit_prop_guard_member(CppWriter& writer, const ComponentInstance& instance,
                            const PropBinding& binding, std::span<const ir::RecordType> records) {
    if (prop_applied_once(instance, binding)) {
        return; // the one flag of emit_constant_props covers it
    }
    if (data_driven_template_enabled() && is_record_valued_prop(binding.type, records) &&
        !expr_is_constant(*binding.value) && !instance.lazy) {
        return; // compared in place, so no guard is read; an unused private field of the
                // non-template core is a warning
    }
    if (binding.is_callback()) {
        writer.line("bool " + prop_bound_member(instance.ordinal, binding.name) + " = false;");
    } else if (is_record_valued_prop(binding.type, records) || expr_is_constant(*binding.value)) {
        // A record (ADR-103) or a literal is written once; a bound flag is enough. Only a
        // re-evaluated value prop needs the FNV-1a hash.
        writer.line("bool " + prop_bound_member(instance.ordinal, binding.name) + " = false;");
    } else if (prop_guard(binding.type) == PropGuard::Value) {
        writer.line("std::uint64_t " + prop_guard_member(instance.ordinal, binding.name) + " = 0;");
    }
}

void emit_record_instance_prop(CppWriter& writer, std::span<const ir::RecordType> records,
                               const ComponentInstance& instance, const PropBinding& binding,
                               const std::string& value_text, bool first_build) {
    const std::string member_prefix = "this->" + instance_member(instance.ordinal) + ".";
    const std::string member = member_prefix + member_name("prop::" + binding.name);
    // The child runs from its own ticket, in this same flush pass (ADR-056 decision 3).
    const std::string schedule = member_prefix + "schedule_update();";
    const std::string bound = prop_bound_member(instance.ordinal, binding.name);
    // A record prop owns one dirty bit per leaf member (ADR-056), so a write marks every leaf: the
    // child's bindings that read one member re-run, the others do not need to.
    const auto note_leaves = [&] {
        for (const std::string& bit :
             cell_bit_ids("prop::" + binding.name, binding.type, records)) {
            writer.line(member_prefix + "note_dirty(" + instance.type_name +
                        "::" + dirty_bit_name(bit) + ");");
        }
    };
    if (first_build) {
        writer.line(bound + " = true;");
        writer.line(member + " = " + value_text + ";");
        note_leaves();
    } else if (expr_is_constant(*binding.value)) {
        // A constant value (an object literal of literals) is written once.
        writer.open("if (!" + bound + ")");
        writer.line(bound + " = true;");
        writer.line(member + " = " + value_text + ";");
        note_leaves();
        writer.line(schedule);
        writer.close("");
    } else if (binding.value->kind == ir::ExprKind::Ref) {
        // Issue #1610: a list (or record) the caller holds, such as a `list<Row>` state, is
        // compared in place and copied only when it differs, so an unchanged list allocates nothing
        // even when the caller's gate opens.
        writer.open("if (!(" + member + " == " + value_text + "))");
        writer.line(member + " = " + value_text + ";");
        note_leaves();
        writer.line(schedule);
        writer.close("");
    } else {
        // A dynamic value is rebuilt only when a cell it reads is dirty (the caller's gate),
        // compared with the generated defaulted `operator==`, and moved in only when different.
        writer.line("{");
        ++writer.indent;
        writer.line("std::remove_cvref_t<decltype(" + member + ")> next_value = " + value_text +
                    ";");
        writer.open("if (!(" + member + " == next_value))");
        writer.line(member + " = std::move(next_value);");
        note_leaves();
        writer.line(schedule);
        writer.close("");
        --writer.indent;
        writer.line("}");
    }
}

} // namespace tessera::compiler::codegen::internal

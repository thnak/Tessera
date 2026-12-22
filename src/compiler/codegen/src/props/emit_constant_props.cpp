// SPDX-License-Identifier: MIT

#include "core/data_driven_scope.hpp"
#include "core/emit_common.hpp"
#include "emit_constant_props.hpp"
#include "emit_props.hpp"
#include "expr/emit_expr.hpp"
#include "hooks/emit_call_prop.hpp"

#include <algorithm>
#include <string>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool is_string_literal(const ir::Expr& expr) {
    return expr.kind == ir::ExprKind::Literal && std::holds_alternative<std::string>(expr.literal);
}

bool any_applied_once(const std::vector<ComponentInstance>& instances) {
    return std::ranges::any_of(instances, [](const ComponentInstance& instance) {
        return std::ranges::any_of(instance.props, [&](const PropBinding& binding) {
            return prop_applied_once(instance, binding);
        });
    });
}

// One constant value. A string and a list of strings go through the out-of-line helper; the rest is
// a plain store or, for a record, its aggregate initializer.
bool emit_constant_value(CppWriter& writer, const ir::Component& owner,
                         std::span<const ir::RecordType> records, const ComponentInstance& instance,
                         const PropBinding& binding, const std::string& member,
                         std::string& error) {
    const ExprEmission value = emit_initializer_expr(*binding.value, owner, records);
    if (!value.error.empty()) {
        error = "TESSERA_CODEGEN_UNSUPPORTED: " + value.error;
        return false;
    }
    const std::string type = cpp_type(binding.type, records).value_or(std::string());
    const std::vector<ir::ExprPtr>& items = binding.value->operands;
    if (type == "std::string" && is_string_literal(*binding.value)) {
        writer.line("tessera::ui::assign_constant(" + member + ", " + value.text + ");");
    } else if (type == "std::vector<std::string>" && binding.value->kind == ir::ExprKind::Array &&
               !items.empty() && std::ranges::all_of(items, [](const ir::ExprPtr& item) {
                   return item != nullptr && is_string_literal(*item);
               })) {
        const std::string name = "kProp_" + std::to_string(instance.ordinal) + "_" + binding.name;
        writer.line("static constexpr std::string_view " + name + "[] = " + value.text + ";");
        writer.line("tessera::ui::assign_constant(" + member + ", " + name + ");");
    } else {
        writer.line(member + " = " + value.text + ";");
    }
    return true;
}

} // namespace

bool prop_applied_once(const ComponentInstance& instance, const PropBinding& binding) {
    return data_driven_template_enabled() && !instance.lazy && !instance.in_template() &&
           (binding.is_callback() || expr_is_constant(*binding.value));
}

void drop_constant_prop_masks(DirtyPlan& dirty, const std::vector<ComponentInstance>& instances) {
    if (!data_driven_template_enabled()) {
        return;
    }
    std::erase_if(dirty.reads.entries, [&](const BindingReads& entry) {
        if (entry.key.kind != BindingKind::InstanceProp) {
            return false;
        }
        return std::ranges::any_of(instances, [&](const ComponentInstance& instance) {
            return instance.ordinal == entry.key.ordinal &&
                   std::ranges::any_of(instance.props, [&](const PropBinding& binding) {
                       return binding.name == entry.key.name &&
                              prop_applied_once(instance, binding);
                   });
        });
    });
}

void emit_constant_props_member(CppWriter& writer,
                                const std::vector<ComponentInstance>& instances) {
    if (any_applied_once(instances)) {
        writer.line("// The constant and callback props of the instances are assigned once.");
        writer.line("bool constant_props_applied_ = false;");
    }
}

bool emit_constant_props(CppWriter& writer, const ir::Component& owner,
                         std::span<const ir::RecordType> records,
                         const std::vector<ComponentInstance>& instances, std::string& error) {
    if (!any_applied_once(instances)) {
        return true;
    }
    writer.open("if (!constant_props_applied_)");
    writer.line("constant_props_applied_ = true;");
    for (const ComponentInstance& instance : instances) {
        bool named = false;
        for (const PropBinding& binding : instance.props) {
            if (!prop_applied_once(instance, binding)) {
                continue;
            }
            if (!named) {
                writer.line("// " + instance.component_id + " instance (pre-order index " +
                            std::to_string(instance.ordinal) + ").");
                named = true;
            }
            const std::string member = "this->" + instance_member(instance.ordinal) + "." +
                                       member_name("prop::" + binding.name);
            const bool ok =
                binding.is_callback()
                    ? emit_callback_lambda(writer, member, binding, error)
                    : emit_constant_value(writer, owner, records, instance, binding, member, error);
            if (!ok) {
                return false;
            }
        }
    }
    writer.close("");
    return true;
}

} // namespace tessera::compiler::codegen::internal

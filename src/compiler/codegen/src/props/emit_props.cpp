// SPDX-License-Identifier: MIT

// Component prop and callback-prop instantiation (docs/design/compiler.md section 11). A library
// component such as `Field` is an ordinary declared component here: its props are the declared prop
// records, its callback prop is a record-typed prop bound through the node's events, and its
// children ride the static `Children` slot. There is no Field-specific branch.

#include "core/emit_common.hpp"
#include "core/emit_prop_values.hpp"
#include "emit_constant_props.hpp"
#include "emit_props.hpp"
#include "events/emit_events.hpp"
#include "expr/emit_expr.hpp"
#include "expr/value_ops.hpp"
#include "hooks/emit_call_prop.hpp"
#include "plan/emit_dynamic.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.substr(0, prefix.size()) == prefix;
}

const ir::Prop* find_declared_prop(const ir::Component& target, std::string_view name) {
    for (const ir::Prop& prop : target.props) {
        if (prop.name == name) {
            return &prop;
        }
    }
    return nullptr;
}

const ir::Handler* find_handler(const ir::Component& owner, std::string_view id) {
    for (const ir::Handler& handler : owner.handlers) {
        if (handler.id == id) {
            return &handler;
        }
    }
    return nullptr;
}

const ir::Binding* find_binding(const ir::IrModule& module, std::string_view id,
                                std::string_view component) {
    for (const ir::Binding& binding : module.bindings) {
        if (binding.id == id && binding.component == component) {
            return &binding;
        }
    }
    return nullptr;
}

// Resolves the handler a callback prop names to the generated callable (`handler_1` or `on_pick`)
// and checks that it takes exactly the prop's payload record (or no parameter for a payload-free
// `callback` prop). A scalar callback's handler may also take none, as TypeScript lets a callback
// take fewer arguments than it is given; `ignores_payload` says so.
bool resolve_callback(const ir::IrModule& module, const ir::Component& owner, const ir::Prop& prop,
                      std::string_view target_id, std::string& callable, bool& ignores_payload,
                      std::string& error) {
    std::vector<ir::Param> params;
    if (starts_with(target_id, "handler::")) {
        const ir::Handler* handler = find_handler(owner, target_id);
        if (handler == nullptr) {
            return fail(error, "callback prop `" + prop.name + "` names unknown handler `" +
                                   std::string(target_id) + "`");
        }
        callable = method_name(handler->id);
        params = handler->params;
    } else if (starts_with(target_id, "bind::")) {
        const ir::Binding* binding = find_binding(module, target_id, owner.id);
        if (binding == nullptr) {
            return fail(error, "callback prop `" + prop.name + "` names unknown binding `" +
                                   std::string(target_id) + "` of this component");
        }
        callable = binding->region;
        params = binding->params;
    } else {
        return fail(error, "callback prop `" + prop.name + "` must name a handler");
    }
    if (prop.type == "callback") {
        if (!params.empty()) {
            return fail(error, "callback prop `" + prop.name +
                                   "` needs a handler taking no "
                                   "parameter");
        }
        return true;
    }
    const std::string_view scalar = ir::scalar_callback_payload(prop.type);
    const std::string expected = scalar.empty() ? prop.type : std::string(scalar);
    ignores_payload = !scalar.empty() && params.empty();
    if (ignores_payload) {
        return true;
    }
    if (params.size() != 1 || params.front().type != expected) {
        return fail(error, "callback prop `" + prop.name + "` needs a handler taking one `" +
                               expected + "` parameter");
    }
    return true;
}

bool collect_value(const ir::Component& owner, const ir::Component& target, std::string_view name,
                   const ir::Expr& value, ComponentInstance& instance, std::string& error,
                   std::span<const ir::RecordType> records) {
    const ir::Prop* prop = find_declared_prop(target, name);
    if (prop == nullptr) {
        return fail(error,
                    "component `" + target.name + "` has no prop `" + std::string(name) + "`");
    }
    if (prop->type == "children" || prop->type == "list<element>") {
        return fail(error, "`" + prop->name + "` of component `" + target.name +
                               "` is a slot; pass its content as JSX");
    }
    if (!is_value_prop_type(prop->type, records)) {
        return fail(error, "callback prop `" + std::string(name) + "` of component `" +
                               target.name + "` is bound through the node's events, not a value");
    }
    if (!prop_value_matches(prop->type, value, records)) {
        std::string got = value.kind == ir::ExprKind::Array ? "array" : "literal";
        if (value.kind == ir::ExprKind::Literal) {
            got = std::string(literal_kind(value.literal)) + " literal";
        } else if (value.kind == ir::ExprKind::Record) {
            got = "`" + value.type + "` record value";
        }
        return fail(error, "prop `" + std::string(name) + "` of component `" + target.name +
                               "` expects `" + prop->type + "`, got a " + got);
    }
    // A nullable value (an omittable record prop, `T | null`) has no plain form to assign.
    if (value.kind == ir::ExprKind::Ref &&
        expr_ir_type_string(value, owner, records) == "optional<" + prop->type + ">") {
        return fail(error, "prop `" + std::string(name) + "` of component `" + target.name +
                               "` expects `" + prop->type +
                               "`, got a value that may be null; declare the prop `" +
                               std::string(name) + "?: " + prop->type + "`");
    }
    instance.props.push_back(PropBinding{prop->name, prop->type, &value, {}});
    return true;
}

bool collect_callback(const ir::IrModule& module, const ir::Component& owner,
                      const ir::Component& target, std::string_view name,
                      std::string_view target_id, ComponentInstance& instance, std::string& error) {
    const ir::Prop* prop = find_declared_prop(target, name);
    if (prop == nullptr) {
        return fail(error,
                    "component `" + target.name + "` has no prop `" + std::string(name) + "`");
    }
    if (is_value_prop_type(prop->type) || prop->type == "children" ||
        prop->type == "list<element>") {
        return fail(error, "prop `" + std::string(name) + "` of component `" + target.name +
                               "` is not a callback prop");
    }
    if (callback_prop_type(prop->type).empty()) {
        return fail(error, "callback prop `" + std::string(name) + "` of component `" +
                               target.name + "` has type `" + prop->type +
                               "` with no scene record mapping");
    }
    std::string callable;
    bool ignores_payload = false;
    if (!resolve_callback(module, owner, *prop, target_id, callable, ignores_payload, error)) {
        return false;
    }
    PropBinding binding{prop->name, prop->type, nullptr, std::move(callable)};
    binding.ignores_payload = ignores_payload;
    if (const ir::Handler* handler = find_handler(owner, target_id)) {
        binding.captures = handler->captures;
    }
    instance.props.push_back(std::move(binding));
    return true;
}

} // namespace

bool is_value_prop_type(std::string_view ir_type, std::span<const ir::RecordType> records) {
    // ADR-131: a named slot (`element`) is a value, its presence; an indexed slot is not.
    if (ir_type == "bool" || ir_type == "int" || ir::is_floating_type(ir_type) ||
        ir_type == "string" || ir_type == "color" || ir_type == "length" || ir_type == "node_ref" ||
        ir_type == "element") {
        return true;
    }
    if (ir_type == "list<element>") {
        return false;
    }
    for (const std::string_view wrapper : {"list<", "optional<"}) {
        if (ir_type.size() > wrapper.size() + 1 && ir_type.rfind(wrapper, 0) == 0 &&
            ir_type.back() == '>') {
            return is_value_prop_type(
                ir_type.substr(wrapper.size(), ir_type.size() - wrapper.size() - 1), records);
        }
    }
    // ADR-051: a prop whose type is a declared record is a value (the generated aggregate struct).
    for (const ir::RecordType& record : records) {
        if (record.name == ir_type) {
            return true;
        }
    }
    return false;
}

PropGuard prop_guard(std::string_view ir_type, std::span<const ir::RecordType> records) {
    if (ir_type == "callback") {
        return PropGuard::Callback;
    }
    if (!is_value_prop_type(ir_type, records)) {
        return PropGuard::None;
    }
    if (text_value_type(ir_type)) {
        return PropGuard::Value;
    }
    if (!list_element(ir_type).empty() && text_value_type(list_element(ir_type))) {
        return PropGuard::Value;
    }
    // A declared record is a value but has no generated equality/hash in this slice (ADR-051
    // section 5), so its assignment is unguarded: it copies on every refresh, like a list.
    return PropGuard::None;
}

std::string prop_guard_member(unsigned ordinal, std::string_view name) {
    return "child_" + std::to_string(ordinal) + "_prop_" + std::string(name) + "_hash_";
}

std::string prop_bound_member(unsigned ordinal, std::string_view name) {
    return "child_" + std::to_string(ordinal) + "_prop_" + std::string(name) + "_bound_";
}

bool collect_instance_props(const ir::IrModule& module, const ir::Component& owner,
                            const ir::Node& node, const ir::Component& target,
                            ComponentInstance& instance, std::string& error) {
    // Declared prop order first, so the generated assignments do not depend on the source order of
    // the attributes.
    for (const ir::Prop& prop : target.props) {
        const auto found = node.props.find(prop.name);
        if (found != node.props.end() && found->second) {
            if (!collect_value(owner, target, prop.name, *found->second, instance, error,
                               module.types)) {
                return false;
            }
        }
    }
    for (const auto& [name, value] : node.props) {
        if (find_declared_prop(target, name) == nullptr) {
            return fail(error, "component `" + target.name + "` has no prop `" + name + "`");
        }
    }
    for (const auto& [name, target_id] : node.events) {
        if (!collect_callback(module, owner, target, name, target_id, instance, error)) {
            return false;
        }
    }
    return true;
}

namespace {

// Appends one literal element to an FNV-1a prop-value hash. Only literal list elements are hashed
// here; a non-literal element makes the whole prop fall back to an unguarded assignment.
bool emit_literal_hash(CppWriter& writer, const std::string& hash_var, const ir::Expr& item) {
    if (item.kind != ir::ExprKind::Literal) {
        return false;
    }
    const std::string text = literal_text(item.literal);
    if (std::holds_alternative<std::string>(item.literal)) {
        // A bare string literal would bind the bool overload; name the string_view explicitly.
        writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var + ", std::string_view(" +
                    text + "));");
        return true;
    }
    writer.line(hash_var + " = tessera::ui::effect_hash(" + hash_var + ", " + text + ");");
    return true;
}

// Builds the allocation-free change-detection statements for one value prop. Returns false when the
// prop (or one list element) has no printable/hashable form; the caller then assigns unguarded.
bool build_value_guard(CppWriter& out, const PropBinding& binding, const ir::Component& owner,
                       std::span<const ir::RecordType> records, const std::string& hash_var,
                       std::string& error) {
    const std::string_view element = list_element(binding.type);
    if (element.empty()) {
        if (!printable_text_expression(*binding.value, owner, records)) {
            return false;
        }
        out.line("std::uint64_t " + hash_var + " = tessera::ui::kEffectHashSeed;");
        return emit_value_ops(out, *binding.value, owner, records, {}, hash_var, "", error);
    }
    out.line("std::uint64_t " + hash_var + " = tessera::ui::kEffectHashSeed;");
    if (binding.value->kind == ir::ExprKind::Array) {
        out.line(hash_var + " = tessera::ui::effect_hash(" + hash_var +
                 ", static_cast<std::int64_t>(" + std::to_string(binding.value->operands.size()) +
                 "));");
        for (const ir::ExprPtr& item : binding.value->operands) {
            if (!emit_literal_hash(out, hash_var, *item)) {
                return false;
            }
        }
        return true;
    }
    if (binding.value->kind != ir::ExprKind::Ref) {
        return false;
    }
    const ExprEmission value = emit_expr(*binding.value, owner);
    if (!value.error.empty()) {
        return false;
    }
    out.line(hash_var + " = tessera::ui::effect_hash(" + hash_var + ", static_cast<std::int64_t>(" +
             value.text + ".size()));");
    out.open("for (const auto& guard_value : " + value.text + ")");
    if (element == "string" || element == "color") {
        out.line(hash_var + " = tessera::ui::effect_hash(" + hash_var +
                 ", std::string_view(guard_value));");
    } else {
        out.line(hash_var + " = tessera::ui::effect_hash(" + hash_var + ", guard_value);");
    }
    out.close("");
    return true;
}

} // namespace

// The prop assignments of one instance, as the owner's apply_props() makes them. `first_build`
// is the push a lazy branch makes before it builds its instance: every value is evaluated (the
// dirty gates are skipped, the owner's cells may have been consumed while the branch was unbuilt)
// and the child is not scheduled, because its build() applies its own state.
bool emit_instance_props(CppWriter& writer, const ir::Component& owner,
                         std::span<const ir::RecordType> records, const DirtyPlan& dirty,
                         const ComponentInstance& instance, bool first_build, std::string& error) {
    if (std::ranges::all_of(instance.props, [&](const PropBinding& binding) {
            return !first_build && prop_applied_once(instance, binding);
        })) {
        return true;
    }
    writer.line("// " + instance.component_id + " instance (pre-order index " +
                std::to_string(instance.ordinal) + ") props.");
    const std::string member_prefix = "this->" + instance_member(instance.ordinal) + ".";
    for (const PropBinding& binding : instance.props) {
        const std::string member = member_prefix + member_name("prop::" + binding.name);
        if (!first_build && prop_applied_once(instance, binding)) {
            continue;
        }
        if (binding.is_callback()) {
            // A callback prop's lambda is built once; re-binding it on every update would
            // allocate and replace the same callable.
            const std::string bound = prop_bound_member(instance.ordinal, binding.name);
            writer.line("if (!" + bound + ") {");
            ++writer.indent;
            writer.line(bound + " = true;");
            if (!emit_callback_lambda(writer, member, binding, error)) {
                return false;
            }
            --writer.indent;
            writer.line("}");
            continue;
        }
        ExprEmission value = emit_initializer_expr(*binding.value, owner, records);
        if (!value.error.empty()) {
            return fail(error, value.error);
        }
        // The owner re-evaluates a prop only when a cell it reads is dirty, and a written prop
        // marks its bit on the child (ADR-056).
        const bool gated =
            !first_build &&
            open_dirty_gate(writer, dirty, BindingKind::InstanceProp, instance.ordinal,
                            binding.name,
                            "prop:" + std::to_string(instance.ordinal) + ":" + binding.name);
        const std::string note = member_prefix + "note_dirty(" + instance.type_name +
                                 "::" + dirty_bit_name("prop::" + binding.name) + ");";
        // The child runs from its own ticket, in this same flush pass (ADR-056 decision 3).
        const std::string schedule = member_prefix + "schedule_update();";
        // ADR-103: a record, a list of records or an optional record (emit_record_props.cpp).
        if (is_record_valued_prop(binding.type, records)) {
            emit_record_instance_prop(writer, records, instance, binding, value.text, first_build);
            close_dirty_gate(writer, gated);
            continue;
        }
        // A literal prop never changes: write it once and skip the hash on every later pass.
        if (expr_is_constant(*binding.value)) {
            const std::string bound = prop_bound_member(instance.ordinal, binding.name);
            writer.line("if (!" + bound + ") {");
            ++writer.indent;
            writer.line(bound + " = true;");
            writer.line(member + " = " + value.text + ";");
            writer.line(note);
            if (!first_build) {
                writer.line(schedule);
            }
            --writer.indent;
            writer.line("}");
            close_dirty_gate(writer, gated);
            continue;
        }
        // Value props are hash-guarded: an unchanged value copies and allocates nothing, the
        // same deterministic FNV-1a contract as apply_state() (docs/design/compiler.md 11).
        CppWriter guard;
        guard.indent = writer.indent;
        const std::string hash_var =
            "prop_" + std::to_string(instance.ordinal) + "_" + binding.name + "_hash";
        if (prop_guard(binding.type) == PropGuard::Value &&
            build_value_guard(guard, binding, owner, records, hash_var, error)) {
            const std::string hash_member = prop_guard_member(instance.ordinal, binding.name);
            writer.text += guard.text;
            writer.line("if (" + hash_var + " != " + hash_member + ") {");
            ++writer.indent;
            writer.line(hash_member + " = " + hash_var + ";");
            writer.line(member + " = " + value.text + ";");
            writer.line(note);
            if (!first_build) {
                writer.line(schedule);
            }
            --writer.indent;
            writer.line("}");
            close_dirty_gate(writer, gated);
            continue;
        }
        writer.line(member + " = " + value.text + ";");
        writer.line(note);
        if (!first_build) {
            writer.line(schedule);
        }
        close_dirty_gate(writer, gated);
    }
    return true;
}

bool emit_apply_props_with_context(CppWriter& writer, const ir::Component& owner,
                                   const ir::IrModule& module,
                                   std::span<const ir::RecordType> records, const DirtyPlan& dirty,
                                   const std::vector<ComponentInstance>& instances,
                                   const DynamicPlan& plan, std::string& error) {
    // ADR-066 item 5 (issue #802): the provider push (emit_provider_push.cpp) runs first, then the
    // prop assignments. A provider push alone is enough to need the pass: a component whose
    // instance takes no props still provides its context value to that instance.
    std::map<std::string, const ir::Node*> provided;
    const bool provides = collect_providers(owner, provided);
    bool any = provides || !forwarded_contexts(owner, module, instances).empty();
    for (const ComponentInstance& instance : instances) {
        any = any || !instance.props.empty();
    }
    if (!any) {
        return true;
    }
    writer.open("void " + owner.name + "::apply_props()");
    if (!emit_provider_pushes(writer, owner, module, provided, instances, plan, error)) {
        return false;
    }
    emit_slot_context_pushes(writer, owner, module, slot_contexts(owner, module), error);
    emit_forwarded_context_pushes(writer, owner, module, instances, plan,
                                  forwarded_contexts(owner, module, instances));
    if (!error.empty()) {
        return false;
    }
    if (!emit_constant_props(writer, owner, records, instances, error)) {
        return false;
    }
    for (const ComponentInstance& instance : instances) {
        if (instance.in_template()) {
            continue; // a per-item instance's props are set by its item builder/content pass
        }
        if (instance.props.empty()) {
            continue;
        }
        // A lazy branch's instance is not built until its first show: its props are pushed by
        // build_branch_<n>() then, and by this pass only once it exists.
        if (instance.lazy) {
            writer.open("if (" + branch_member(instance.ordinal, "built_") + ")");
        }
        if (!emit_instance_props(writer, owner, records, dirty, instance, false, error)) {
            return false;
        }
        if (instance.lazy) {
            writer.close("");
        }
    }
    writer.close("");
    writer.line("");
    return true;
}

bool emit_apply_props(CppWriter& writer, const ir::Component& owner,
                      std::span<const ir::RecordType> records, const DirtyPlan& dirty,
                      const std::vector<ComponentInstance>& instances, std::string& error) {
    // No provider push: the caller has no module here. Every component pass in this slice calls
    // `emit_apply_props_with_context`; this form stays for callers outside the component pass.
    static const ir::IrModule empty_module;
    static const DynamicPlan empty_plan;
    return emit_apply_props_with_context(writer, owner, empty_module, records, dirty, instances,
                                         empty_plan, error);
}

} // namespace tessera::compiler::codegen::internal

// SPDX-License-Identifier: MIT

// Shared helpers of hook lowering: first-error reporting, callee names and expressions.

#include "hook_lowering_internal.hpp"
#include "record_internal.hpp"
#include "tessera/compiler/lowering/component_names.hpp"
#include "tessera/compiler/lowering/expression_lowering.hpp"

#include <optional>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering {

void configure_module_context(HookLoweringContext& context, const jsx::Module& module,
                              bool host_actions) {
    context.tier = module.tier;
    context.host_actions = host_actions;
    context.declared_types.clear();
    context.type_guards.clear();
    for (const jsx::ModuleItem& item : module.items) {
        if (item.kind == jsx::ItemKind::TypeAlias && !item.name.empty()) {
            context.declared_types.push_back(item.name);
        }
        if (item.kind == jsx::ItemKind::Helper && item.type &&
            item.type->kind == jsx::TypeKind::Predicate && item.guard_body) {
            context.type_guards.push_back(
                TypeGuardBinding{item.name, item.type->text, item.guard_body.get()});
        }
        if (item.kind == jsx::ItemKind::Helper && item.helper_body) {
            FunctionBinding binding;
            binding.name = item.name;
            for (const jsx::HelperParam& param : item.helper_params) {
                binding.params.push_back(param.name);
            }
            binding.body = item.helper_body.get();
            context.functions.push_back(std::move(binding));
        }
    }
}

} // namespace tessera::compiler::lowering

namespace tessera::compiler::lowering::internal {

void fail_hook(HookState& state, std::string_view code, std::string_view message, jsx::Span span,
               std::string_view suggestion) {
    if (state.error) {
        return; // keep the first error; a later hook does not replace it
    }
    state.error = jsx::Diagnostic{code,
                                  jsx::Severity::Error,
                                  std::string(message),
                                  state.context.source_map.resolve(span),
                                  std::string(suggestion),
                                  std::nullopt,
                                  std::string(state.context.file)};
}

std::string callee_name(const jsx::Expr& call) {
    if (call.kind != jsx::ExprKind::Call || call.operands.empty() || !call.operands[0]) {
        return {};
    }
    const jsx::Expr& callee = *call.operands[0];
    return callee.kind == jsx::ExprKind::Identifier ? callee.text : std::string();
}

ir::ExprPtr lower_component_expression(HookState& state, const jsx::Expr& expr,
                                       const NameResolver& names) {
    ExpressionLoweringContext context{state.context.source_map, state.context.file, &names};
    // Issue #1610: the declared types an index read dispatches on.
    context.props = state.context.declared_props;
    context.records = state.context.records;
    context.states = state.context.states != nullptr ? state.context.states : state.states_view;
    context.tier = state.context.tier;
    context.type_guards = &state.context.type_guards;
    context.declared_types = &state.context.declared_types;
    context.functions = &state.context.functions;
    context.component_refs = state.context.component_refs;
    ExpressionLoweringResult lowered = lower_expression(expr, context);
    if (!lowered) {
        if (!state.error && !lowered.error().empty()) {
            state.error = lowered.error().front();
        }
        if (!state.error) {
            fail_hook(state, "TESSERA_IR_MALFORMED", "the expression produced no IR", expr.span);
        }
        return nullptr;
    }
    return std::move(*lowered);
}

std::optional<ir::ExprPtr> lower_record_list_initial(HookState& state,
                                                     const ir::RecordType& element,
                                                     const jsx::Expr& initial,
                                                     const ComponentNames& names) {
    if (initial.kind == jsx::ExprKind::Array) {
        std::vector<ir::ExprPtr> rows;
        for (const jsx::ExprPtr& item : initial.operands) {
            RecordLoweringState record_state{state.context.source_map, state.context.file,
                                             std::nullopt, nullptr, &names};
            ir::ExprPtr row =
                item && item->kind == jsx::ExprKind::Object
                    ? lower_record_value(record_state, *item, element, *state.context.records)
                    : nullptr;
            if (!row) {
                if (!state.error && record_state.error) {
                    state.error = std::move(record_state.error);
                }
                if (!state.error) {
                    fail_hook(state, "TESSERA_IR_RECORD_VALUE",
                              "an element of a `list<" + element.name +
                                  ">` initial is an object literal of `" + element.name + "`",
                              item ? item->span : initial.span);
                }
                return std::nullopt;
            }
            rows.push_back(std::move(row));
        }
        return ir::make_array(std::move(rows));
    }
    if (initial.kind != jsx::ExprKind::Call || initial.operands.size() != 2 ||
        !initial.operands[0] || !initial.operands[1]) {
        return std::nullopt;
    }
    const jsx::Expr& callee = *initial.operands[0];
    const jsx::Expr& arrow = *initial.operands[1];
    if (callee.kind != jsx::ExprKind::Member || callee.text != "map" ||
        callee.operands.size() != 1 || !callee.operands[0] || arrow.kind != jsx::ExprKind::Arrow ||
        arrow.params.empty() || arrow.params.size() > 2 || arrow.arrow_block_body ||
        arrow.operands.size() != 1 || !arrow.operands[0] ||
        arrow.operands[0]->kind != jsx::ExprKind::Object ||
        (arrow.params.size() == 2 && arrow.params[0] == arrow.params[1])) {
        return std::nullopt;
    }
    ir::ExprPtr list = lower_component_expression(state, *callee.operands[0], names);
    if (!list) {
        return std::nullopt;
    }
    ComponentNames inner = names;
    inner.add_local(arrow.params[0]);
    const std::string index = arrow.params.size() == 2 ? arrow.params[1] : std::string();
    if (!index.empty()) {
        inner.add_local(index, "int");
    }
    RecordLoweringState record_state{state.context.source_map, state.context.file, std::nullopt,
                                     &inner};
    ir::ExprPtr value =
        lower_record_value(record_state, *arrow.operands[0], element, *state.context.records);
    if (!value) {
        if (!state.error && record_state.error) {
            state.error = std::move(record_state.error);
        }
        return std::nullopt;
    }
    return ir::make_list_map(std::move(list), arrow.params[0], index, std::move(value));
}

std::optional<ir::ExprPtr> lower_record_list_setter(HookState& state, const ir::RecordType& element,
                                                    const jsx::Expr& value,
                                                    const NameResolver& names) {
    if (value.kind != jsx::ExprKind::Array) {
        return std::nullopt;
    }
    std::vector<ir::ExprPtr> elements;
    std::vector<ir::ExprPtr> parts;
    bool spread = false;
    const auto flush = [&] {
        if (!elements.empty()) {
            parts.push_back(ir::make_array(std::move(elements)));
            elements.clear();
        }
    };
    for (const jsx::ExprPtr& item : value.operands) {
        if (!item) {
            fail_hook(state, "TESSERA_IR_MALFORMED", "an array literal has a missing element",
                      value.span);
            return std::nullopt;
        }
        if (item->kind == jsx::ExprKind::Spread) {
            if (item->operands.size() != 1 || !item->operands[0]) {
                fail_hook(state, "TESSERA_IR_MALFORMED", "a spread needs one source", item->span);
                return std::nullopt;
            }
            ir::ExprPtr source = lower_component_expression(state, *item->operands[0], names);
            if (!source) {
                return std::nullopt;
            }
            flush();
            parts.push_back(std::move(source));
            spread = true;
            continue;
        }
        ir::ExprPtr lowered;
        if (item->kind == jsx::ExprKind::Object) {
            RecordLoweringState record_state{state.context.source_map, state.context.file,
                                             std::nullopt, &names};
            lowered = lower_record_value(record_state, *item, element, *state.context.records);
            if (!lowered && !state.error && record_state.error) {
                state.error = std::move(record_state.error);
            }
        } else {
            lowered = lower_component_expression(state, *item, names);
        }
        if (!lowered) {
            return std::nullopt;
        }
        elements.push_back(std::move(lowered));
    }
    if (!spread) {
        return ir::make_array(std::move(elements));
    }
    flush();
    return parts.size() == 1 ? std::move(parts.front()) : ir::make_list_concat(std::move(parts));
}

std::optional<ir::ExprPtr> lower_record_state_setter(HookState& state, const std::string& type,
                                                     const jsx::Expr& value,
                                                     const NameResolver& names) {
    if (type.empty() || state.context.records == nullptr) {
        return std::nullopt;
    }
    const std::optional<std::string_view> record_name =
        record_name_of(*state.context.records, type);
    const ir::RecordType* record =
        record_name ? find_record(*state.context.records, *record_name) : nullptr;
    const jsx::Expr* value_expr = &value;
    const std::optional<std::string_view> list_element = list_element_of(type);
    const std::optional<std::string_view> element_name =
        list_element ? record_name_of(*state.context.records, *list_element) : std::nullopt;
    const ir::RecordType* element_record =
        element_name ? find_record(*state.context.records, *element_name) : nullptr;
    if (element_record != nullptr && value_expr->kind == jsx::ExprKind::Array) {
        return lower_record_list_setter(state, *element_record, *value_expr, names);
    }
    // Issue #1533: a `const` local holding the record literal (a folded `useMemo` spread or a
    // component `const`) is the same record value as writing the literal inline.
    if (value_expr->kind == jsx::ExprKind::Identifier) {
        if (const std::optional<LocalBinding> binding = names.local_binding(value_expr->text);
            binding && binding->field.empty() && binding->initializer != nullptr &&
            binding->initializer->kind == jsx::ExprKind::Object) {
            value_expr = binding->initializer;
        }
    }
    if (record == nullptr || value_expr->kind != jsx::ExprKind::Object) {
        return std::nullopt;
    }
    RecordLoweringState record_state{state.context.source_map, state.context.file, std::nullopt,
                                     &names};
    ir::ExprPtr lowered =
        lower_record_value(record_state, *value_expr, *record, *state.context.records);
    if (!lowered && record_state.error && !state.error) {
        state.error = std::move(record_state.error);
    }
    return lowered;
}

} // namespace tessera::compiler::lowering::internal

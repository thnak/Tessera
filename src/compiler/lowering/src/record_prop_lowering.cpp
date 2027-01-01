// SPDX-License-Identifier: MIT

// ADR-103: an object literal (or an array of them) on a component reference lowers to a record
// value (or a list of them) of the callee's declared prop type. Kept apart from
// component_lowering.cpp, which owns the attribute dispatch, so each file stays one responsibility.

#include "node_lowering_internal.hpp"
#include "record_internal.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

const CalleeProp* find_callee_prop(const NodeState& state, const ir::Node& node,
                                   std::string_view name, bool& callee_known) {
    callee_known = false;
    if (state.context.callee_props == nullptr) {
        return nullptr;
    }
    const auto callee = state.context.callee_props->find(node.component);
    if (callee == state.context.callee_props->end()) {
        return nullptr;
    }
    callee_known = true;
    for (const CalleeProp& prop : callee->second) {
        if (prop.name == name) {
            return &prop;
        }
    }
    return nullptr;
}

} // namespace

bool is_object_array_value(const jsx::Expr& value) {
    return value.kind == jsx::ExprKind::Array &&
           std::any_of(value.operands.begin(), value.operands.end(),
                       [](const jsx::ExprPtr& element) {
                           return element && element->kind == jsx::ExprKind::Object;
                       });
}

// ADR-103: an object literal (or an array of them) on a component reference lowers to a record
// value (or a list of them) of the callee's declared prop type. The caller's own names resolve
// field values, so `options={{ max: props.max }}` reads the cell it names; the callee's AST is
// never needed because the project-wide table of declared props carries the type.
bool lower_record_prop(NodeState& state, std::string_view name, const jsx::Expr& value,
                       jsx::Span span, ir::Node& node) {
    const std::vector<ir::RecordType>* records = state.context.records;
    bool callee_known = false;
    const CalleeProp* prop = find_callee_prop(state, node, name, callee_known);
    if (records == nullptr || !callee_known) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "an object literal as a prop of `" + node.component +
                      "` needs the declared props of that component, which this entry point "
                      "does not have",
                  span);
        return false;
    }
    if (prop == nullptr) {
        fail_node(state, "TESSERA_IR_UNKNOWN_PROP",
                  "component `" + node.component + "` has no prop `" + std::string(name) + "`",
                  span);
        return false;
    }
    const bool array = value.kind == jsx::ExprKind::Array;
    const std::string_view element_type =
        array ? list_element_of(prop->type).value_or(std::string_view()) : prop->type;
    const std::optional<std::string_view> record_name = record_name_of(*records, element_type);
    const ir::RecordType* record = record_name ? find_record(*records, *record_name) : nullptr;
    if (record == nullptr || (array && prop->type.rfind("list<", 0) != 0)) {
        fail_node(state, "TESSERA_IR_UNSUPPORTED",
                  "prop `" + std::string(name) + "` of `" + node.component + "` is `" + prop->type +
                      "`, so " + (array ? "an array of object literals" : "an object literal") +
                      " is not one of its forms",
                  span,
                  array ? "declare the prop as `Record[]` of a type alias"
                        : "declare the prop with a type alias, `type X = { ... }`");
        return false;
    }
    RecordLoweringState record_state{state.context.source_map, state.context.file, std::nullopt,
                                     &state.names};
    ir::ExprPtr lowered;
    if (!array) {
        lowered = lower_record_value(record_state, value, *record, *records);
    } else {
        std::vector<ir::ExprPtr> elements;
        elements.reserve(value.operands.size());
        bool ok = true;
        for (const jsx::ExprPtr& element : value.operands) {
            if (!element || element->kind != jsx::ExprKind::Object) {
                fail_node(state, "TESSERA_IR_RECORD_VALUE",
                          "prop `" + std::string(name) + "` is `" + prop->type +
                              "`, so each element is an object literal",
                          element ? element->span : span);
                return false;
            }
            ir::ExprPtr item = lower_record_value(record_state, *element, *record, *records);
            ok = item != nullptr;
            if (!ok) {
                break;
            }
            elements.push_back(std::move(item));
        }
        if (ok) {
            lowered = ir::make_array(std::move(elements));
        }
    }
    if (!lowered) {
        if (!state.error && record_state.error) {
            state.error = std::move(record_state.error);
        }
        if (!state.error) {
            fail_node(state, "TESSERA_IR_RECORD_VALUE",
                      "prop `" + std::string(name) + "` does not lower to a `" + record->name +
                          "` value",
                      span);
        }
        return false;
    }
    node.props[std::string(name)] = std::move(lowered);
    return true;
}

std::vector<CalleeProp> lower_callee_props(const HookLoweringContext& context) {
    std::vector<ir::Prop> props;
    LoweredHooks hooks;
    NodeState state{context, hooks};
    if (lower_declared_props(state, props) != DeclaredPropsKind::Lowered) {
        return {};
    }
    std::vector<CalleeProp> callee;
    callee.reserve(props.size());
    for (const ir::Prop& prop : props) {
        callee.push_back(CalleeProp{prop.name, prop.type});
    }
    return callee;
}

CalleeProps
build_callee_props(std::span<const CalleeFile> files, const TypeNameTable* types,
                   const std::vector<ir::RecordType>* records,
                   const std::unordered_map<const jsx::TypeNode*, std::string>* anonymous_records) {
    CalleeProps table;
    for (const CalleeFile& file : files) {
        const ModuleSource& source = file.source;
        for (std::size_t i = 0; i < source.module->items.size(); ++i) {
            const jsx::ModuleItem& item = source.module->items[i];
            const rules::ComponentAnalysis* analysis = item.kind == jsx::ItemKind::Component
                                                           ? source.analysis->find_component(i)
                                                           : nullptr;
            if (analysis == nullptr) {
                continue;
            }
            HookLoweringContext context{item,
                                        *analysis,
                                        *source.source_map,
                                        source.file,
                                        file.component_refs,
                                        source.module,
                                        types,
                                        records,
                                        anonymous_records,
                                        file.css_modules,
                                        source.analysis};
            configure_module_context(context, *source.module);
            // The file's own reference carries the id: a library component may compile renamed.
            const auto own = std::find_if(
                file.component_refs.begin(), file.component_refs.end(),
                [&item](const ComponentRef& reference) { return reference.name == item.name; });
            if (own != file.component_refs.end()) {
                table[own->id] = lower_callee_props(context);
            }
        }
    }
    return table;
}

} // namespace tessera::compiler::lowering::internal

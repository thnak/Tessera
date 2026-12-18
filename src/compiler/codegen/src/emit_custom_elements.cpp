// SPDX-License-Identifier: MIT

// Collection, declarations and detail helpers for generated `<CustomElement>` bindings (issue
// #1432). The member definitions live in emit_custom_elements_source.cpp so each TU stays under the
// 500-line hard limit.

#include "custom_element_scope.hpp"
#include "emit_custom_elements.hpp"
#include "emit_dynamic.hpp"
#include "emit_events.hpp"
#include "emit_handler_captures.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

std::string input_kind_for(std::string_view jsx_name) {
    if (jsx_name == "onPointer") {
        return "pointer";
    }
    if (jsx_name == "onKey") {
        return "key";
    }
    if (jsx_name == "onWheel") {
        return "wheel";
    }
    if (jsx_name == "onText") {
        return "text";
    }
    if (jsx_name == "onGamepad") {
        return "gamepad";
    }
    return {};
}

std::string manifest_event_name(std::string_view jsx_name) {
    if (jsx_name.size() <= 2 || jsx_name.substr(0, 2) != "on") {
        return {};
    }
    std::string out(jsx_name.substr(2));
    out.front() = static_cast<char>(std::tolower(static_cast<unsigned char>(out.front())));
    return out;
}

const ir::RecordType* find_record(std::span<const ir::RecordType> records, std::string_view name) {
    for (const ir::RecordType& record : records) {
        if (record.name == name) {
            return &record;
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

const ir::Handler* find_handler(const ir::Component& component, std::string_view id) {
    for (const ir::Handler& handler : component.handlers) {
        if (handler.id == id) {
            return &handler;
        }
    }
    return nullptr;
}

std::string infer_prop_type(const ir::Expr& expr, const ir::Component& component,
                            std::string_view name) {
    switch (expr.kind) {
    case ir::ExprKind::Literal:
        if (std::holds_alternative<bool>(expr.literal)) {
            return "bool";
        }
        if (std::holds_alternative<std::int64_t>(expr.literal)) {
            return "int";
        }
        if (std::holds_alternative<double>(expr.literal)) {
            return "float";
        }
        return "string";
    case ir::ExprKind::Array:
        if (expr.operands.size() == 2) {
            return "vec2";
        }
        if (expr.operands.size() == 3) {
            return "vec3";
        }
        if (expr.operands.size() == 4) {
            return "vec4";
        }
        if (expr.operands.size() == 16) {
            return "mat4";
        }
        return "string";
    case ir::ExprKind::Ref:
        if (expr.id == "state::" + std::string(name)) {
            for (const ir::State& state : component.state) {
                if (state.id == expr.id) {
                    return state.type;
                }
            }
        }
        return "string";
    default:
        return "string";
    }
}

std::string prop_type_for(const CustomElementSchema* schema, const ir::Expr& expr,
                          const ir::Component& component, std::string_view name) {
    if (schema != nullptr) {
        for (const CustomElementPropSchema& prop : schema->props) {
            if (prop.name == name) {
                return prop.type;
            }
        }
    }
    return infer_prop_type(expr, component, name);
}

// Resolves one `handler::`/`bind::` event target to its generated member name and payload record.
// A handler inside a list template that reads the loop names resolves its leading capture
// parameters against that template (issue #1196); the item record stores their current values.
bool resolve_target(const ir::Component& component, const std::vector<const ir::Binding*>& bindings,
                    const ListTemplate* template_list, std::span<const ir::RecordType> records,
                    std::string_view jsx_name, std::string_view target, std::string& method,
                    std::vector<ir::Param>& params, std::vector<HandlerCapture>& captures,
                    std::string& error) {
    if (target.rfind("handler::", 0) == 0) {
        const ir::Handler* handler = find_handler(component, target);
        if (handler == nullptr) {
            return fail(error, "event `" + std::string(jsx_name) + "` names unknown handler `" +
                                   std::string(target) + "`");
        }
        if (!handler->captures.empty()) {
            if (template_list == nullptr) {
                return fail(error, "event `" + std::string(jsx_name) +
                                       "` handler reads loop names, "
                                       "but a custom element is not inside a loop template");
            }
            if (!resolve_handler_captures(*handler, *template_list, captures, error, records)) {
                return false;
            }
        }
        method = method_name(handler->id);
        params = handler->params;
        return true;
    }
    if (target.rfind("bind::", 0) == 0) {
        const ir::Binding* binding = find_binding(bindings, target);
        if (binding == nullptr) {
            return fail(error, "event `" + std::string(jsx_name) + "` names unknown binding `" +
                                   std::string(target) + "`");
        }
        method = binding->region;
        params = binding->params;
        return true;
    }
    return fail(error, "custom element event `" + std::string(jsx_name) +
                           "` names neither a handler nor a binding");
}

std::string bind_record_param(const std::vector<ir::Param>& params, std::string_view jsx_name,
                              std::span<const ir::RecordType> records, std::string& error) {
    if (params.empty()) {
        return {};
    }
    if (params.size() > 1) {
        fail(error, "custom element event `" + std::string(jsx_name) +
                        "` handler takes more than one parameter");
        return {};
    }
    const std::string& type = params.front().type;
    if (find_record(records, type) == nullptr) {
        fail(error, "custom element event `" + std::string(jsx_name) + "` payload record `" + type +
                        "` has no generated C++ record");
        return {};
    }
    return type;
}

bool common_attribute(std::string_view name) {
    return name == "key" || name == "ref" || name == "className" || name == "style" ||
           name == "id" || name == "role" || name == "element" || name == "props" ||
           name == "automationId" || name.rfind("aria-", 0) == 0 || name.rfind("on", 0) == 0;
}

bool collect_props(const ir::Node& node, const ir::Component& component,
                   std::vector<CustomElementPropValue>& out) {
    const CustomElementSchema* schema = active_custom_element_schema(node.element);
    for (const auto& [name, value] : node.props) {
        if (!value) {
            continue;
        }
        if (schema != nullptr) {
            const bool declared =
                std::any_of(schema->props.begin(), schema->props.end(),
                            [&](const CustomElementPropSchema& prop) { return prop.name == name; });
            if (!declared) {
                continue; // common node metadata flattened into node.props, not a manifest prop
            }
        } else if (common_attribute(name)) {
            continue;
        }
        out.push_back(CustomElementPropValue{name, prop_type_for(schema, *value, component, name),
                                             value.get()});
    }
    return true;
}

bool collect_site(const ir::Node& node, unsigned ordinal, const ir::Component& component,
                  const ir::IrModule& module, const ListTemplate* template_list,
                  const std::vector<const ir::Binding*>& bindings, CustomElementSite& site,
                  std::string& error) {
    site.ordinal = ordinal;
    site.element_id = node.element;
    site.node_field = "element_node_" + std::to_string(ordinal) + "_";
    site.props_field = "element_props_" + std::to_string(ordinal) + "_";
    collect_props(node, component, site.props);
    unsigned next_slot = 0;
    for (const auto& [jsx_name, target] : node.events) {
        if (jsx_name == "onSizeChange") {
            continue; // a layout observation, wired through the ordinary event-adapter path
        }
        CustomElementBinding binding;
        binding.jsx_name = jsx_name;
        std::vector<ir::Param> params;
        if (!resolve_target(component, bindings, template_list, module.types, jsx_name, target,
                            binding.method, params, binding.captures, error)) {
            return false;
        }
        // A manifest event may legally be named `pointer` (attribute `onPointer`); when the
        // schema declares it or the handler payload names a generated `CustomElement_*` record,
        // treat the attribute as that manifest event rather than the generic input stream.
        bool manifest_attribute = false;
        if (const CustomElementSchema* schema = active_custom_element_schema(node.element);
            schema != nullptr) {
            manifest_attribute = std::any_of(schema->events.begin(), schema->events.end(),
                                             [&](const CustomElementEventSchema& event) {
                                                 return manifest_event_name(jsx_name) == event.name;
                                             });
        }
        if (!params.empty() && params.front().type.starts_with("CustomElement_")) {
            manifest_attribute = true;
        }
        if (const std::string kind = input_kind_for(jsx_name);
            !kind.empty() && !manifest_attribute) {
            binding.input_kind = kind;
            binding.event_name.clear();
            if (!params.empty()) {
                if (params.size() > 1 || params.front().type != "ElementEvent") {
                    return fail(error, "custom element input event `" + jsx_name +
                                           "` handler takes no parameter or one ElementEvent");
                }
                if (find_record(module.types, params.front().type) == nullptr) {
                    return fail(error, "custom element input event `" + jsx_name +
                                           "` needs the generated ElementEvent record");
                }
                binding.param_type = params.front().type;
            }
            binding.slot = next_slot++;
            site.input_events.push_back(std::move(binding));
            continue;
        }
        binding.event_name = manifest_event_name(jsx_name);
        if (binding.event_name.empty()) {
            return fail(error, "custom element event `" + jsx_name +
                                   "` has no manifest event name (expected `on` + PascalCase)");
        }
        binding.param_type = bind_record_param(params, jsx_name, module.types, error);
        if (!error.empty()) {
            return false;
        }
        binding.slot = next_slot++;
        site.custom_events.push_back(std::move(binding));
    }
    return true;
}

const ListTemplate* enclosing_list(const DynamicPlan& plan, unsigned ordinal) {
    const ListTemplate* best = nullptr;
    for (const ListTemplate& list : plan.lists) {
        if (ordinal >= list.ordinal && ordinal < list.subtree_end &&
            (best == nullptr ||
             list.subtree_end - list.ordinal < best->subtree_end - best->ordinal)) {
            best = &list;
        }
    }
    return best;
}

bool retained_inner_list(const DynamicPlan& plan, const ListTemplate& list) {
    for (const ListTemplate& outer : plan.lists) {
        if (std::find(outer.slot_lists.begin(), outer.slot_lists.end(), list.ordinal) !=
            outer.slot_lists.end()) {
            return true;
        }
    }
    return false;
}

// The template ordinal whose item group owns this conditional branch ordinal (0: component level).
unsigned branch_owner_template(const DynamicPlan& plan, unsigned branch_ordinal) {
    for (const DynamicGroup& group : plan.groups) {
        for (const DynamicChild& child : group.children) {
            if (child.kind == DynamicChildKind::Conditional && child.ordinal == branch_ordinal) {
                return group.template_ordinal;
            }
        }
    }
    return 0;
}

bool walk_sites(const ir::Node& node, const ir::Component& component, const ir::IrModule& module,
                const DynamicPlan& plan, const std::vector<const ir::Binding*>& bindings,
                std::vector<unsigned>& branches, unsigned& ordinal,
                std::vector<CustomElementSite>& sites, std::string& error) {
    ++ordinal;
    const unsigned here = ordinal;
    const bool pushed = node.condition != nullptr;
    if (pushed) {
        branches.push_back(here);
    }
    if (node.kind == ir::NodeKind::CustomElement) {
        const ListTemplate* list = enclosing_list(plan, here);
        if (list != nullptr && retained_inner_list(plan, *list)) {
            if (pushed) {
                branches.pop_back();
            }
            return fail(error, "a `<CustomElement>` inside a retained inner list (`" +
                                   list->node->id +
                                   "`) is not supported by generated mounting; move it out of "
                                   "the nested list");
        }
        CustomElementSite site;
        if (!collect_site(node, here, component, module, list, bindings, site, error)) {
            if (pushed) {
                branches.pop_back();
            }
            return false;
        }
        if (list != nullptr) {
            site.in_template = true;
            site.template_ordinal = list->ordinal;
        }
        for (const unsigned branch_ordinal : branches) {
            const unsigned owner = branch_owner_template(plan, branch_ordinal);
            if (owner == 0) {
                site.outer_branches.push_back(branch_ordinal);
            } else if (list != nullptr && owner == list->ordinal) {
                site.item_branches.push_back(branch_ordinal);
            } else {
                site.outer_branches.push_back(branch_ordinal);
            }
        }
        sites.push_back(std::move(site));
    }
    for (const ir::Node& child : node.children) {
        if (!walk_sites(child, component, module, plan, bindings, branches, ordinal, sites,
                        error)) {
            if (pushed) {
                branches.pop_back();
            }
            return false;
        }
    }
    if (node.item_template && !walk_sites(*node.item_template, component, module, plan, bindings,
                                          branches, ordinal, sites, error)) {
        if (pushed) {
            branches.pop_back();
        }
        return false;
    }
    if (node.fallback && !walk_sites(*node.fallback, component, module, plan, bindings, branches,
                                     ordinal, sites, error)) {
        if (pushed) {
            branches.pop_back();
        }
        return false;
    }
    if (pushed) {
        branches.pop_back();
    }
    return true;
}

} // namespace

bool tree_has_custom_element(const ir::Node& node) {
    if (node.kind == ir::NodeKind::CustomElement) {
        return true;
    }
    for (const ir::Node& child : node.children) {
        if (tree_has_custom_element(child)) {
            return true;
        }
    }
    if (node.item_template && tree_has_custom_element(*node.item_template)) {
        return true;
    }
    return node.fallback && tree_has_custom_element(*node.fallback);
}

bool collect_custom_elements(const ir::Component& component, const ir::IrModule& module,
                             const DynamicPlan& plan,
                             const std::vector<const ir::Binding*>& bindings,
                             std::vector<CustomElementSite>& sites, std::string& error) {
    unsigned ordinal = 0;
    std::vector<unsigned> branches;
    return walk_sites(component.root, component, module, plan, bindings, branches, ordinal, sites,
                      error);
}

bool custom_elements_have_dynamic(const std::vector<CustomElementSite>& sites) {
    return std::any_of(sites.begin(), sites.end(),
                       [](const CustomElementSite& site) { return site.dynamic(); });
}

bool list_has_custom_elements(std::span<const CustomElementSite> sites, const ListTemplate& list) {
    return std::any_of(sites.begin(), sites.end(), [&](const CustomElementSite& site) {
        return site.in_template && site.template_ordinal == list.ordinal;
    });
}

std::string custom_element_capture_field(unsigned ordinal, unsigned slot, std::size_t index) {
    return "element_capture_" + std::to_string(ordinal) + "_" + std::to_string(slot) + "_" +
           std::to_string(index) + "_";
}

} // namespace tessera::compiler::codegen::internal

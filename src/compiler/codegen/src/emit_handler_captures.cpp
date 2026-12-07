// SPDX-License-Identifier: MIT

#include "emit_events.hpp"
#include "emit_handler_captures.hpp"

#include <algorithm>
#include <optional>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

const ir::Handler* find_handler(const ir::Component& component, std::string_view id) {
    for (const ir::Handler& handler : component.handlers) {
        if (handler.id == id) {
            return &handler;
        }
    }
    return nullptr;
}

bool collect_node(const ir::Component& component, const ListTemplate& list, const ir::Node& node,
                  bool is_template_root, HandlerCaptureTable& table, std::string& error) {
    if (node.loop && !is_template_root) {
        return true; // a nested template is its own plan entry
    }
    for (const auto& [event, target] : node.events) {
        (void)event;
        const ir::Handler* handler = find_handler(component, target);
        if (handler == nullptr || handler->captures.empty()) {
            continue;
        }
        std::vector<HandlerCapture> captures;
        if (!resolve_handler_captures(*handler, list, captures, error)) {
            return false;
        }
        table[handler->id] = std::move(captures);
    }
    for (const ir::Node& child : node.children) {
        if (!collect_node(component, list, child, false, table, error)) {
            return false;
        }
    }
    return true;
}

} // namespace

bool resolve_handler_captures(const ir::Handler& handler, const ListTemplate& list,
                              std::vector<HandlerCapture>& out, std::string& error) {
    out.clear();
    for (const std::string& name : handler.captures) {
        if (name == list.item) {
            out.push_back({name, list.element_type, list.element_cpp, false});
        } else if (!list.index.empty() && name == list.index) {
            out.push_back({name, "int", "int", true});
        } else {
            error = "TESSERA_CODEGEN_UNSUPPORTED: handler `" + handler.id + "` reads `" + name +
                    "`, which the list template of `" + list.node->id + "` does not declare";
            return false;
        }
    }
    return true;
}

bool collect_handler_captures(const ir::Component& component, const DynamicPlan& plan,
                              HandlerCaptureTable& table, std::string& error) {
    for (const ListTemplate& list : plan.lists) {
        if (list.node != nullptr &&
            !collect_node(component, list, *list.node, true, table, error)) {
            return false;
        }
    }
    return true;
}

std::optional<PayloadParams> handler_params(const ir::Handler& handler,
                                            const HandlerCaptureTable& table) {
    std::optional<PayloadParams> params = payload_params(handler.params);
    const auto found = table.find(handler.id);
    if (!params || found == table.end()) {
        return params;
    }
    std::string decl;
    std::string types;
    std::string args;
    std::vector<std::string> names;
    for (const HandlerCapture& capture : found->second) {
        const std::string type =
            capture.is_index ? capture.cpp_type : "const " + capture.cpp_type + "&";
        decl += type + " " + capture.name + ", ";
        types += type + ", ";
        args += capture.name + ", ";
        names.push_back(capture.name);
    }
    params->decl = decl + params->decl;
    params->types = types + params->types;
    params->args = args + params->args;
    params->names.insert(params->names.begin(), names.begin(), names.end());
    return params;
}

std::vector<ir::Param> handler_action_params(const ir::Handler& handler,
                                             const HandlerCaptureTable& table) {
    std::vector<ir::Param> params = handler.params;
    const auto found = table.find(handler.id);
    if (found != table.end()) {
        for (const HandlerCapture& capture : found->second) {
            params.push_back(ir::Param{capture.name, capture.ir_type});
        }
    }
    return params;
}

} // namespace tessera::compiler::codegen::internal

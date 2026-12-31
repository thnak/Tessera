// SPDX-License-Identifier: MIT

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

// ---------------------------------------------------------------------------
// Issue #1239: field-granular captures. `Handler::captures` names the loop item/index the handler
// reads; for a record item whose reads are all plain dotted refs (`n.id`, `n.meta.id`) the handler
// takes one leading parameter per leaf instead of the whole record, and the stored/captured value
// is the leaf. A whole-record read (`n` itself), an optional-chain read, or a read with no
// resolvable leaf type keeps the whole-record capture. The body's leaf reads resolve through
// `payload_field_locals` (`emit_payload_locals.cpp`), which maps a dotted param name (`n_id`)
// back to the dotted path (`n.id`).
// ---------------------------------------------------------------------------

void collect_expr_reads(const ir::Expr* expr, std::string_view loop_name,
                        std::vector<std::string>& reads) {
    if (expr == nullptr) {
        return;
    }
    if (expr->kind == ir::ExprKind::Ref) {
        const std::string_view id = expr->id;
        const std::size_t dot = id.find('.');
        if ((dot == std::string_view::npos ? id : id.substr(0, dot)) == loop_name) {
            reads.push_back(std::string(id));
            return;
        }
    }
    // An optional-chain read (`n?.meta.id`) has no dotted-ref spelling; recording it as the whole
    // name keeps the whole-record capture, which is always correct.
    if (expr->kind == ir::ExprKind::OptionalField) {
        reads.push_back(std::string(loop_name));
        return;
    }
    if (expr->kind == ir::ExprKind::ListIndex) {
        // `n.tags[0]` reads the list member `n.tags`; the element read is the operand walk below,
        // and `expr.id` (a member path off the element) only qualifies a whole-record capture.
        if (!expr->id.empty()) {
            reads.push_back(std::string(loop_name));
            return;
        }
    }
    for (const ir::ExprPtr& operand : expr->operands) {
        collect_expr_reads(operand.get(), loop_name, reads);
    }
    for (const ir::RecordField& field : expr->fields) {
        collect_expr_reads(field.value.get(), loop_name, reads);
    }
    for (const ir::TemplatePart& part : expr->parts) {
        collect_expr_reads(part.expr.get(), loop_name, reads);
    }
}

void collect_action_reads(const std::vector<ir::Action>& actions, std::string_view loop_name,
                          std::vector<std::string>& reads) {
    for (const ir::Action& action : actions) {
        collect_expr_reads(action.value.get(), loop_name, reads);
        collect_expr_reads(action.guard.get(), loop_name, reads);
        for (const ir::ExprPtr& arg : action.args) {
            collect_expr_reads(arg.get(), loop_name, reads);
        }
        collect_action_reads(action.then_actions, loop_name, reads);
        collect_action_reads(action.else_actions, loop_name, reads);
        collect_action_reads(action.catch_actions, loop_name, reads);
        collect_action_reads(action.finally_actions, loop_name, reads);
    }
}

const ir::RecordType* find_record(std::span<const ir::RecordType> records,
                                  std::string_view ir_type) {
    for (const ir::RecordType& record : records) {
        if (record.name == ir_type) {
            return &record;
        }
    }
    return nullptr;
}

bool collect_node(const ir::Component& component, const ListTemplate& list, const ir::Node& node,
                  bool is_template_root, HandlerCaptureTable& table, std::string& error,
                  std::span<const ir::RecordType> records) {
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
        if (!resolve_handler_captures(*handler, list, captures, error, records)) {
            return false;
        }
        table[handler->id] = std::move(captures);
    }
    for (const ir::Node& child : node.children) {
        if (!collect_node(component, list, child, false, table, error, records)) {
            return false;
        }
    }
    if (node.item_template &&
        !collect_node(component, list, *node.item_template, false, table, error, records)) {
        return false;
    }
    if (node.fallback &&
        !collect_node(component, list, *node.fallback, false, table, error, records)) {
        return false;
    }
    return true;
}

} // namespace

std::vector<std::string> handler_dotted_reads(const ir::Handler& handler,
                                              std::string_view loop_name) {
    std::vector<std::string> all;
    collect_action_reads(handler.actions, loop_name, all);
    std::vector<std::string> distinct;
    for (const std::string& read : all) {
        if (std::find(distinct.begin(), distinct.end(), read) == distinct.end()) {
            distinct.push_back(read);
        }
    }
    return distinct;
}

std::string handler_leaf_ir_type(std::span<const ir::RecordType> records,
                                 std::string_view item_type, std::string_view path) {
    const std::size_t dot = path.find('.');
    if (dot == std::string_view::npos) {
        return std::string(item_type);
    }
    // The running type is owned (`std::string`), not a view into a temporary `optional<...>`
    // spelling: an optional member re-wraps its type for the next step.
    std::string type(item_type);
    std::string_view rest = path.substr(dot + 1);
    while (!rest.empty()) {
        std::string_view current = type;
        if (current.rfind("optional<", 0) == 0 && current.back() == '>') {
            current = std::string_view(current).substr(9, current.size() - 10);
        }
        const ir::RecordType* record = find_record(records, current);
        if (record == nullptr) {
            return {};
        }
        const std::size_t next = rest.find('.');
        const std::string_view name = next == std::string_view::npos ? rest : rest.substr(0, next);
        const ir::RecordMember* member = nullptr;
        for (const ir::RecordMember& candidate : record->members) {
            if (candidate.name == name) {
                member = &candidate;
                break;
            }
        }
        if (member == nullptr) {
            return {};
        }
        type = member->optional ? "optional<" + member->type + ">" : member->type;
        if (next == std::string_view::npos) {
            return type;
        }
        rest = rest.substr(next + 1);
    }
    return {};
}

std::string handler_leaf_param_name(std::string_view path) {
    std::string name;
    for (const char c : path) {
        name += c == '.' ? '_' : c;
    }
    return name;
}

namespace {

// The capture of one loop item. A record item the handler reads only through resolvable dotted
// leaves is captured field-granularly (issue #1239): one capture per leaf, at this position.
bool capture_item(const ir::Handler& handler, const std::string& name,
                  const std::string& element_type, const std::string& element_cpp,
                  std::span<const ir::RecordType> records, std::vector<HandlerCapture>& out,
                  std::string& error) {
    if (find_record(records, element_type) == nullptr) {
        out.push_back({name, element_type, element_cpp, false, "", false});
        return true;
    }
    const std::vector<std::string> reads = handler_dotted_reads(handler, name);
    bool expand = !reads.empty();
    for (const std::string& read : reads) {
        if (read == name || handler_leaf_ir_type(records, element_type, read).empty()) {
            expand = false;
            break;
        }
    }
    if (!expand) {
        out.push_back({name, element_type, element_cpp, false, "", true});
        return true;
    }
    for (const std::string& read : reads) {
        const std::string leaf_type = handler_leaf_ir_type(records, element_type, read);
        const std::optional<std::string> cpp = cpp_type(leaf_type, records);
        if (!cpp) {
            error = "TESSERA_CODEGEN_UNSUPPORTED: handler `" + handler.id + "` reads `" + read +
                    "`, whose type `" + leaf_type + "` has no C++ form";
            return false;
        }
        out.push_back({read, leaf_type, *cpp, false, read, false});
    }
    return true;
}

} // namespace

bool resolve_handler_captures(const ir::Handler& handler, const ListTemplate& list,
                              std::vector<HandlerCapture>& out, std::string& error,
                              std::span<const ir::RecordType> records) {
    out.clear();
    for (const std::string& name : handler.captures) {
        // The list's own names, then, for a list inside a list, the names of the one around it.
        const std::string* element_type = nullptr;
        const std::string* element_cpp = nullptr;
        if (name == list.item) {
            element_type = &list.element_type;
            element_cpp = &list.element_cpp;
        } else if (list.outer_ordinal != 0 && name == list.outer_item) {
            element_type = &list.outer_element_type;
            element_cpp = &list.outer_element_cpp;
        } else if ((!list.index.empty() && name == list.index) ||
                   (!list.outer_index.empty() && name == list.outer_index)) {
            out.push_back({name, "int", "int", true, "", false});
            continue;
        } else {
            error = "TESSERA_CODEGEN_UNSUPPORTED: handler `" + handler.id + "` reads `" + name +
                    "`, which the list template of `" + list.node->id + "` does not declare";
            return false;
        }
        if (!capture_item(handler, name, *element_type, *element_cpp, records, out, error)) {
            return false;
        }
    }
    return true;
}

bool collect_handler_captures(const ir::Component& component, const DynamicPlan& plan,
                              HandlerCaptureTable& table, std::string& error,
                              std::span<const ir::RecordType> records) {
    for (const ListTemplate& list : plan.lists) {
        if (list.node != nullptr &&
            !collect_node(component, list, *list.node, true, table, error, records)) {
            return false;
        }
    }
    return true;
}

std::optional<PayloadParams> handler_params(const ir::Handler& handler,
                                            const HandlerCaptureTable& table,
                                            std::span<const ir::RecordType> records) {
    std::optional<PayloadParams> params = payload_params(handler.params, records);
    const auto found = table.find(handler.id);
    if (!params || found == table.end()) {
        return params;
    }
    std::string decl;
    std::string types;
    std::string args;
    std::vector<std::string> names;
    std::vector<std::string> each_type;
    for (const HandlerCapture& capture : found->second) {
        const std::string type =
            capture.is_index ? capture.cpp_type : "const " + capture.cpp_type + "&";
        const std::string param =
            capture.leaf_path.empty() ? capture.name : handler_leaf_param_name(capture.leaf_path);
        decl += type + " " + param + ", ";
        types += type + ", ";
        args += param + ", ";
        names.push_back(param);
        each_type.push_back(type);
    }
    params->decl = decl + params->decl;
    params->types = types + params->types;
    params->args = args + params->args;
    params->names.insert(params->names.begin(), names.begin(), names.end());
    params->each_type.insert(params->each_type.begin(), each_type.begin(), each_type.end());
    return params;
}

std::vector<ir::Param> handler_action_params(const ir::Handler& handler,
                                             const HandlerCaptureTable& table) {
    std::vector<ir::Param> params = handler.params;
    const auto found = table.find(handler.id);
    if (found != table.end() && !found->second.empty()) {
        params.push_back(ir::Param{"", std::string(kActionCaptureBoundary)});
        for (const HandlerCapture& capture : found->second) {
            // Issue #1239: a leaf capture's action param is named for its path (`n_id`), which
            // `payload_field_locals` maps back to the dotted read (`n.id`) in the body.
            params.push_back(ir::Param{capture.leaf_path.empty()
                                           ? capture.name
                                           : handler_leaf_param_name(capture.leaf_path),
                                       capture.ir_type});
        }
    }
    return params;
}

} // namespace tessera::compiler::codegen::internal

// SPDX-License-Identifier: MIT

// Module-level checks (docs/specs/ir-v1.md sections 1, 6, 9 and 11).

#include "validate_depth.hpp"
#include "validate_internal.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tessera::compiler::ir {
namespace {

constexpr std::string_view kBindPrefix = "bind::";

// Calls `visit` for every `Component` node reference in a node tree, in pre-order.
template<typename Fn> void for_each_component_ref(const Node& node, Fn&& visit) {
    if (node.kind == NodeKind::Component) {
        visit(node);
    }
    for (const Node& child : node.children) {
        for_each_component_ref(child, visit);
    }
    if (node.fallback) {
        for_each_component_ref(*node.fallback, visit);
    }
    if (node.item_template) {
        for_each_component_ref(*node.item_template, visit);
    }
}

// Section 3.4: a reference cycle (A's tree references B whose tree references A) would instantiate
// components forever, so the reference graph is validated acyclic. The first back edge is reported
// at the Component node that closes it; the DFS follows components in module order, so the
// diagnostic is deterministic.
bool visit_components(ValidationContext& context, const std::string& id,
                      std::unordered_map<std::string, int>& color, bool& reported) {
    constexpr int kOnStack = 1;
    constexpr int kDone = 2;
    int& state = color[id];
    if (state == kOnStack) {
        return true;
    }
    if (state == kDone) {
        return false;
    }
    state = kOnStack;
    const auto found = context.components.find(id);
    if (found != context.components.end()) {
        bool cycle = false;
        for_each_component_ref(found->second->root, [&](const Node& reference) {
            if (cycle) {
                return;
            }
            if (reference.component.empty()) {
                return; // dynamic component expression: resolved and bounded at run time
            }
            if (!visit_components(context, reference.component, color, reported)) {
                return;
            }
            cycle = true;
            if (!reported) {
                context.report("TESSERA_IR_CYCLE",
                               "component reference cycle: `" + id + "` reaches `" +
                                   reference.component + "`, which is already being instantiated",
                               reference.source);
                reported = true;
            }
        });
        if (cycle) {
            return true;
        }
    }
    state = kDone;
    return false;
}

void check_component_cycles(ValidationContext& context) {
    // ADR-140 section 3.2 (#1797): interpreted units may declare recursive components, bounded by
    // the scene walk's depth budget; the IR records that with `recursive-component` in
    // `dynamicFeatures`. Compiled units keep the acyclic-reference rule below.
    if (std::find(context.module.dynamic_features.begin(), context.module.dynamic_features.end(),
                  "recursive-component") != context.module.dynamic_features.end()) {
        return;
    }
    std::unordered_map<std::string, int> color;
    bool reported = false;
    for (const Component& component : context.module.components) {
        visit_components(context, component.id, color, reported);
    }
}

void check_bindings(ValidationContext& context) {
    for (std::size_t i = 0; i < context.module.bindings.size(); ++i) {
        const Binding& binding = context.module.bindings[i];
        const bool prefixed =
            binding.id.rfind(kBindPrefix, 0) == 0 && binding.id.size() > kBindPrefix.size();
        if (!prefixed) {
            context.report("TESSERA_IR_BINDING",
                           "binding id `" + binding.id + "` must be bind::<id>", binding.source);
        } else if (binding.region != binding.id.substr(kBindPrefix.size())) {
            context.report("TESSERA_IR_BINDING",
                           "binding `" + binding.id + "` has region `" + binding.region +
                               "`, expected the id without `bind::`",
                           binding.source);
        }
        const auto first = context.bindings.find(binding.id);
        if (first != context.bindings.end() && first->second != &binding) {
            context.report("TESSERA_IR_DUPLICATE_ID", "duplicate binding id `" + binding.id + "`",
                           binding.source);
        }
        validate_span(context, binding.source, "binding `" + binding.id + "`");
        if (i > 0 && !(context.module.bindings[i - 1].id < binding.id)) {
            context.report("TESSERA_IR_ORDER", "bindings must be sorted by id", binding.source);
        }
        for (const auto& param : binding.params) {
            validate_type(context, param.type, binding.source);
        }
        if (!binding.return_type.empty()) {
            validate_type(context, binding.return_type, binding.source);
        }
        if (context.used_bindings.count(binding.id) == 0) {
            context.report("TESSERA_IR_BINDING",
                           "binding `" + binding.id + "` is not used by any event or effect",
                           binding.source);
        }
    }
}

void check_previews(ValidationContext& context) {
    for (const auto& binding : context.module.bindings) {
        if (!binding.preview) {
            continue;
        }
        const Component* owner = nullptr;
        for (const auto& component : context.module.components) {
            if (component.id == binding.component) {
                owner = &component;
                break;
            }
        }
        if (owner == nullptr) {
            context.report("TESSERA_IR_UNRESOLVED",
                           "binding `" + binding.id + "` names unknown component `" +
                               binding.component + "`",
                           binding.source);
            continue;
        }
        const ComponentScope scope = make_scope(*owner);
        LocalNames locals;
        for (const auto& param : binding.params) {
            locals.push_back(param.name);
        }
        validate_actions(context, scope, locals, binding.preview->actions, binding.source);
        validate_expr(context, scope, locals, binding.preview->return_value.get(), binding.source);
    }
}

void check_unused_types(ValidationContext& context) {
    // Section 9: a declared record no component uses is a warning, not an error (it is additive
    // data the project may keep for a later slice). Reported after every component, so the
    // `used_types` set is complete. A duplicate name is reported once, by the duplicate-id rule
    // above, so the dead-entry warning follows the first declaration only.
    for (const RecordType& type : context.module.types) {
        if (context.used_types.count(type.name) != 0) {
            continue;
        }
        const auto registered = context.types.find(type.name);
        if (registered == context.types.end() || registered->second != &type) {
            continue;
        }
        context.report("TESSERA_IR_UNUSED_TYPE",
                       "record type `" + type.name + "` is declared but no component uses it",
                       type.source);
    }
}

} // namespace

namespace {

void check_bounds(std::size_t count, int depth, IrBoundViolation& out, const SourceSpan& where) {
    if (out.hit) {
        return;
    }
    if (depth > kMaxIrDepth) {
        out.hit = true;
        out.code = "TESSERA_IR_LIMIT_DEPTH";
        out.detail = "tree is deeper than " + std::to_string(kMaxIrDepth) + " levels";
        out.where = where;
    } else if (count > kMaxIrNodes) {
        out.hit = true;
        out.code = "TESSERA_IR_LIMIT_NODES";
        out.detail = "module has more than " + std::to_string(kMaxIrNodes) + " nodes";
        out.where = where;
    }
}

// Node trees: `children` (a vector) plus the two owned slots. The stack is explicit, and children
// are pushed in reverse so the visit order matches a pre-order walk -- which keeps the reported
// node, and so the diagnostic, deterministic.
void measure_nodes(const Node& root, std::size_t& count, IrBoundViolation& out) {
    struct Pending {
        const Node* node;
        int depth;
    };
    std::vector<Pending> stack;
    stack.push_back(Pending{&root, 1});
    while (!stack.empty() && !out.hit) {
        const Pending current = stack.back();
        stack.pop_back();
        ++count;
        check_bounds(count, current.depth, out, current.node->source);
        if (out.hit) {
            return;
        }
        if (current.node->item_template) {
            stack.push_back(Pending{current.node->item_template.get(), current.depth + 1});
        }
        if (current.node->fallback) {
            stack.push_back(Pending{current.node->fallback.get(), current.depth + 1});
        }
        for (auto it = current.node->children.rbegin(); it != current.node->children.rend(); ++it) {
            stack.push_back(Pending{&*it, current.depth + 1});
        }
    }
}

// Expression trees are a separate shape -- `operands`, `fields` and template parts rather than
// children -- so the node measurement above does not see them.
void measure_exprs(const ExprPtr& root, std::size_t& count, IrBoundViolation& out,
                   const SourceSpan& where) {
    struct Pending {
        const Expr* expr;
        int depth;
    };
    std::vector<Pending> stack;
    stack.push_back(Pending{root.get(), 1});
    while (!stack.empty() && !out.hit) {
        const Pending current = stack.back();
        stack.pop_back();
        if (current.expr == nullptr) {
            continue;
        }
        ++count;
        check_bounds(count, current.depth, out, where);
        if (out.hit) {
            return;
        }
        for (auto it = current.expr->operands.rbegin(); it != current.expr->operands.rend(); ++it) {
            stack.push_back(Pending{it->get(), current.depth + 1});
        }
        for (auto it = current.expr->fields.rbegin(); it != current.expr->fields.rend(); ++it) {
            stack.push_back(Pending{it->value.get(), current.depth + 1});
        }
        for (auto it = current.expr->parts.rbegin(); it != current.expr->parts.rend(); ++it) {
            stack.push_back(Pending{it->expr.get(), current.depth + 1});
        }
    }
}

// Measures every node tree and expression root in the module. Returns the first violation, so the
// caller can report one diagnostic rather than thousands.
IrBoundViolation measure_module(const IrModule& module) {
    IrBoundViolation out;
    std::size_t count = 0;
    measure_composed_depth(module, out);
    if (out.hit) {
        return out;
    }
    for (const Component& component : module.components) {
        measure_nodes(component.root, count, out);
        if (out.hit) {
            return out;
        }
        for (const auto& binding : module.bindings) {
            if (binding.preview) {
                for (const auto& action : binding.preview->actions) {
                    if (action.value) {
                        measure_exprs(action.value, count, out, binding.source);
                        if (out.hit) {
                            return out;
                        }
                    }
                }
            }
        }
    }
    return out;
}

} // namespace

std::vector<IrDiagnostic> validate(const IrModule& module) {
    ValidationContext context(module);
    const SourceSpan none;

    // Bounds first, before anything walks a tree: docs/design/security.md section 3.2 requires the
    // check *before* the recursive walk, because a walk that overflows on its input cannot report
    // it.
    const IrBoundViolation violation = measure_module(module);
    if (violation.hit) {
        context.report(violation.code, violation.detail, violation.where);
        return std::move(context.diagnostics);
    }
    if (module.ir_version != kIrVersion) {
        context.report("TESSERA_IR_VERSION",
                       "unsupported irVersion " + std::to_string(module.ir_version), none);
    }
    // Section 2.2: the record table first, so a component's type and value resolve against it.
    check_type_table(context);
    for (const auto& component : module.components) {
        if (!context.component_ids.insert(component.id).second) {
            context.report("TESSERA_IR_DUPLICATE_ID",
                           "duplicate component id `" + component.id + "`", component.source);
        }
        context.components.emplace(component.id, &component);
    }
    for (const auto& binding : module.bindings) {
        // The first one wins; later ones are reported as duplicates.
        context.bindings.emplace(binding.id, &binding);
    }
    for (std::size_t i = 0; i < module.components.size(); ++i) {
        const Component& component = module.components[i];
        if (i > 0) {
            const Component& before = module.components[i - 1];
            const bool ordered =
                before.source.file < component.source.file ||
                (before.source.file == component.source.file && before.name < component.name);
            if (!ordered) {
                context.report("TESSERA_IR_ORDER",
                               "components must be sorted by source file, then name",
                               component.source);
            }
        }
        validate_component(context, component);
    }
    check_bindings(context);
    check_previews(context);
    check_component_cycles(context);
    check_stores(context);
    close_used_types(context);
    check_unused_types(context);
    return std::move(context.diagnostics);
}

} // namespace tessera::compiler::ir

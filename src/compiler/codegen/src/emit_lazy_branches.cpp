// SPDX-License-Identifier: MIT

// Which conditional component instances are built on their first show (ADR-087 slice 6), and the
// commitment a `lazy` binding adds to that (ADR-121): an instance of a `lazy(() => import(...))`
// component that cannot be built late is a named diagnostic, not a silent eager build.

#include "codegen_internal.hpp"
#include "emit_dynamic.hpp"
#include "emit_layout_observe.hpp"
#include "emit_props.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// Why a conditional instance must be built with its owner; empty when it can be built late. The
// first reason wins, in the order a reader would fix them. The wording is the diagnostic's.
std::string_view eager_reason(const ir::IrModule& module, const ir::Node& node,
                              const ir::Component& target, const ComponentInstance& instance) {
    if (!node.children.empty()) {
        return "it has slot children, which the owner builds with its own tree";
    }
    if (node.loop || instance.in_template()) {
        return "it is repeated by a list, and a list item owns its instances";
    }
    if (instance.behaviors) {
        return "its component declares a behavior, which the owner's router attaches at build";
    }
    if (target.name == "Form" || target.name == "Field") {
        return "its component has a form role, which the owner wires at build";
    }
    if (observes_size(target, module)) {
        return "its component observes its size (onSizeChange)";
    }
    if (!target.environment.empty() || !slot_contexts(target, module).empty()) {
        return "its component reads a context or an environment value";
    }
    return {};
}

std::string lazy_error(const ir::Node& node, std::string_view reason) {
    return "TESSERA_LAZY_INELIGIBLE: the `lazy` component instance `" + node.id + "` (`" +
           node.component + "`) cannot be built on its first show because " + std::string(reason) +
           "; remove `lazy`, write `mount=\"eager\"` to build it with its owner on purpose, or "
           "make the instance eligible (ADR-121)";
}

} // namespace

bool mark_lazy_branches(const ir::IrModule& module, DynamicPlan& plan,
                        std::vector<ComponentInstance>& instances, std::string& error) {
    for (DynamicGroup& group : plan.groups) {
        for (DynamicChild& child : group.children) {
            if (child.kind != DynamicChildKind::Conditional || child.node == nullptr) {
                continue;
            }
            // A `lazy` mark on a bare element branch (ADR-087 slice 6: node-pointer updates in
            // the owner's passes would each need a guard, so the branch stays eager) is the same
            // broken commitment as an ineligible instance: report it, never build it silently.
            // `mount="eager"` on the branch is the author's explicit opt-out, as for instances.
            if (child.node->kind != ir::NodeKind::Component) {
                if (child.node->lazy && child.node->mount != "eager") {
                    error = lazy_error(*child.node, "it is a bare element branch, which the "
                                                    "owner builds with its own tree");
                    return false;
                }
                continue;
            }
            const ir::Node& node = *child.node;
            // `mount="eager"`: the author asks for the branch to be built with its owner.
            if (node.mount == "eager") {
                continue;
            }
            std::string_view reason;
            // A direct slot child outside a list template is an ordinary caller-owned branch and
            // builds late when its callee is eligible (ADR-121 decision 5); a list item record
            // has no late branch builder, so slot content inside a template stays eager.
            if (group.in_template()) {
                reason = group.slot_host
                             ? "it is inside slot content of a list item, which its host builds "
                               "per item"
                             : "it is inside a list item, which owns its instances";
            }
            const ir::Component* target = find_module_component(module, node.component);
            ComponentInstance* instance = nullptr;
            for (ComponentInstance& candidate : instances) {
                if (candidate.ordinal == child.ordinal) {
                    instance = &candidate;
                    break;
                }
            }
            if (reason.empty() && target != nullptr && instance != nullptr) {
                reason = eager_reason(module, node, *target, *instance);
            }
            if (!reason.empty() || target == nullptr || instance == nullptr) {
                if (node.lazy && !reason.empty()) {
                    error = lazy_error(node, reason);
                    return false;
                }
                continue;
            }
            child.lazy = true;
            child.idle = node.mount == "idle";
            instance->lazy = true;
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal

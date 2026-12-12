// SPDX-License-Identifier: MIT
//
// The composed-depth half of the IR bounds pre-pass (docs/design/security.md section 3.2): the
// depth a component's tree reaches through its `Component` references, composed in topological
// order. Split out of validate.cpp so that file stays under the size gate; `validate.cpp` owns
// `IrBoundViolation` and the single-tree/expression measurements, and calls
// `measure_composed_depth` first.

#include "validate_depth.hpp"
#include "validate_internal.hpp"

#include <algorithm>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tessera::compiler::ir {
namespace {

// The composed depth of one component: its own tree's height plus, at the deepest `Component`
// reference inside it, that component's composed depth - recursively. Instantiation nests the
// callee's tree where the reference sits, so the runtime scene's depth is this composition, not any
// one component's (a chain of 200-deep trees, each referencing the next at its bottom, composes to
// 200 x components levels while every individual tree passes `kMaxIrDepth`). The composition is
// computed here, in the same iterative pre-pass, in topological order (Kahn's algorithm over the
// reference graph): a component's composed depth is known once every component it references is
// known, so no recursion is needed - and none is allowed, because the recursive cycle check below
// would overflow on the very chain this pass must refuse. The first component whose composed depth
// crosses `kMaxIrDepth` is reported with the same code `check_bounds` uses for a single tree, so
// the diagnostic does not grow a second spelling. A reference cycle composes to infinity; it is
// left to `TESSERA_IR_CYCLE` (the cycle is a correctness error with its own diagnostic, and this
// pass must not mask it with a depth one), so components in or downstream of a cycle never become
// ready and are skipped. An unresolved reference instantiates nothing and contributes no depth.
//
// `height` is the component's own tree height. `references` records every `Component` reference
// with its tree depth (the depth at which the callee's tree would be nested), counted once per
// distinct callee for the pending count but folded in full for the maximum.
struct ComponentHeight {
    int height = 0;
    int composed = 0;
    std::vector<std::pair<std::string, int>> references; // (callee id, reference tree depth)
};

} // namespace

void measure_composed_depth(const IrModule& module, IrBoundViolation& out) {
    // Per component: its own tree height and every Component reference with its tree depth. The
    // stack is explicit, matching `measure_nodes`, so a hostile tree cannot overflow this pass
    // either; the walk stops descending a subtree past `kMaxIrDepth` (the single-tree check in
    // `measure_nodes` reports that violation separately, on the earlier pass).
    std::unordered_map<std::string, ComponentHeight> heights;
    for (const Component& component : module.components) {
        ComponentHeight info;
        struct Pending {
            const Node* node;
            int depth;
        };
        std::vector<Pending> stack;
        stack.push_back(Pending{&component.root, 1});
        while (!stack.empty()) {
            const Pending current = stack.back();
            stack.pop_back();
            if (current.depth > info.height) {
                info.height = current.depth;
            }
            if (current.node->kind == NodeKind::Component) {
                info.references.emplace_back(current.node->component, current.depth);
            }
            if (current.depth > kMaxIrDepth) {
                continue; // the single-tree bound reports this; do not descend further here
            }
            if (current.node->item_template) {
                stack.push_back(Pending{current.node->item_template.get(), current.depth + 1});
            }
            if (current.node->fallback) {
                stack.push_back(Pending{current.node->fallback.get(), current.depth + 1});
            }
            for (auto it = current.node->children.rbegin(); it != current.node->children.rend();
                 ++it) {
                stack.push_back(Pending{&*it, current.depth + 1});
            }
        }
        heights.emplace(component.id, std::move(info));
    }

    // Kahn's algorithm: `pending_refs` counts distinct known callees not yet composed; `callers`
    // is the reverse edge list. A duplicate component id keeps the first entry (the duplicate is
    // reported by the table check later, and the composition must not count it twice).
    std::unordered_map<std::string, std::size_t> pending_refs;
    std::unordered_map<std::string, std::vector<std::string>> callers;
    for (const Component& component : module.components) {
        const auto found = heights.find(component.id);
        if (found == heights.end()) {
            continue;
        }
        std::vector<std::string> callees;
        std::size_t known = 0;
        for (const auto& reference : found->second.references) {
            if (heights.count(reference.first) == 0) {
                continue; // unresolved: instantiates nothing
            }
            if (std::find(callees.begin(), callees.end(), reference.first) == callees.end()) {
                callees.push_back(reference.first);
                callers[reference.first].push_back(component.id);
                ++known;
            }
        }
        pending_refs.emplace(component.id, known);
    }
    std::vector<std::string> ready;
    for (const auto& entry : pending_refs) {
        if (entry.second == 0) {
            ready.push_back(entry.first);
        }
    }
    while (!ready.empty() && !out.hit) {
        const std::string id = std::move(ready.back());
        ready.pop_back();
        ComponentHeight& info = heights[id];
        int composed = info.height;
        for (const auto& reference : info.references) {
            const auto callee = heights.find(reference.first);
            if (callee == heights.end()) {
                continue;
            }
            const int through = reference.second - 1 + callee->second.composed;
            if (through > composed) {
                composed = through;
            }
        }
        info.composed = composed;
        if (composed > kMaxIrDepth) {
            // Report at the deepest reference's span - the node that closes the over-deep
            // composition, exactly where the cycle diagnostic reports the closing edge. The
            // reference list carries depths, not nodes, so re-walk the owner's tree (bounded by
            // `kMaxIrDepth` above, so this walk cannot overflow either) for the argmax node.
            const Node* owner_root = nullptr;
            for (const Component& candidate : module.components) {
                if (candidate.id == id) {
                    owner_root = &candidate.root;
                    break;
                }
            }
            const Node* where = nullptr;
            if (owner_root != nullptr) {
                struct Pending {
                    const Node* node;
                    int depth;
                };
                std::vector<Pending> stack;
                stack.push_back(Pending{owner_root, 1});
                int best = -1;
                while (!stack.empty()) {
                    const Pending current = stack.back();
                    stack.pop_back();
                    if (current.node->kind == NodeKind::Component) {
                        const auto callee = heights.find(current.node->component);
                        if (callee != heights.end()) {
                            const int through = current.depth - 1 + callee->second.composed;
                            if (through > best) {
                                best = through;
                                where = current.node;
                            }
                        }
                    }
                    if (current.node->item_template) {
                        stack.push_back(
                            Pending{current.node->item_template.get(), current.depth + 1});
                    }
                    if (current.node->fallback) {
                        stack.push_back(Pending{current.node->fallback.get(), current.depth + 1});
                    }
                    for (auto it = current.node->children.rbegin();
                         it != current.node->children.rend(); ++it) {
                        stack.push_back(Pending{&*it, current.depth + 1});
                    }
                }
            }
            const Component* owner = nullptr;
            for (const Component& candidate : module.components) {
                if (candidate.id == id) {
                    owner = &candidate;
                    break;
                }
            }
            out.hit = true;
            out.code = "TESSERA_IR_LIMIT_DEPTH";
            out.detail = "component `" + id + "` composes to a tree deeper than " +
                         std::to_string(kMaxIrDepth) + " levels through component references";
            if (where != nullptr) {
                out.where = where->source;
            } else if (owner != nullptr) {
                out.where = owner->source;
            } else {
                out.where = SourceSpan{};
            }
        }
        for (const std::string& caller : callers[id]) {
            if (--pending_refs[caller] == 0) {
                ready.push_back(caller);
            }
        }
    }
}

} // namespace tessera::compiler::ir

// SPDX-License-Identifier: MIT

// ADR-132 (docs/specs/ir-v1-multi-root.md): the `Fragment` root of a multi-root component. A
// Fragment owns no scene node: its children are the component's roots, which an instance splices
// into the caller's parent. So it is only a root, it carries nothing but its children, and a root
// that has no position of its own in a parent (a Slot, an Overlay, a Suspense boundary) is not one
// of them.

#include "validate_internal.hpp"

#include <string>

namespace tessera::compiler::ir {

void validate_fragment_node(ValidationContext& context, const Node& node, bool is_root) {
    if (node.kind != NodeKind::Fragment) {
        return;
    }
    // M1: only a component's root.
    if (!is_root) {
        context.report("TESSERA_IR_MALFORMED",
                       "a Fragment is only a component's root (`" + node.id + "`)", node.source);
    }
    // M2: at least one root.
    if (node.children.empty()) {
        context.report("TESSERA_IR_MALFORMED",
                       "a Fragment root holds at least one node (`" + node.id + "`)",
                       node.source);
    }
    // M3: nothing of its own. It has no box, no events and no identity a caller could address.
    const bool carries = !node.props.empty() || !node.style.empty() || !node.events.empty() ||
                         node.text || node.key || node.condition || node.loop ||
                         !node.automation_id.empty() || !node.provider.empty() ||
                         node.provider_value || !node.mount.empty() || node.lazy ||
                         !node.slot.empty() || node.fallback || node.item_template;
    if (carries) {
        context.report("TESSERA_IR_MALFORMED",
                       "a Fragment carries only its children: no props, style, events, text, "
                       "key, condition, loop, automationId or slot (`" +
                           node.id + "`)",
                       node.source);
    }
    // M4: every root takes a position in the caller's parent.
    for (const Node& root : node.children) {
        if (root.kind == NodeKind::Slot) {
            context.report("TESSERA_IR_SLOT",
                           "a Slot is not a root of a multi-root component (`" + root.id + "`)",
                           root.source);
        } else if (root.kind == NodeKind::Overlay || root.kind == NodeKind::Suspense ||
                   root.kind == NodeKind::Fragment) {
            context.report("TESSERA_IR_MALFORMED",
                           "a root of a multi-root component is not " +
                               std::string(root.kind == NodeKind::Fragment ? "a Fragment"
                                           : root.kind == NodeKind::Overlay ? "an Overlay"
                                                                            : "a Suspense") +
                               " (`" + root.id + "`)",
                           root.source);
        }
    }
}

} // namespace tessera::compiler::ir

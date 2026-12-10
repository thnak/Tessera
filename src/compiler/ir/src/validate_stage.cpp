// SPDX-License-Identifier: MIT

// The Stage node kinds (ADR-126, docs/specs/ir-v1.md section 3.7): a `Stage` is a 2D box that owns
// a 3D scene, a `Stage3D` is one element of the Stage catalog. The catalog itself (element ids,
// prop names, ranges) is validated by lowering and the builder, which see the catalog; the IR
// checks the shape: who may contain whom, what a Stage3D may not carry, and the frame-expression
// limits.

#include "validate_internal.hpp"

#include <string>

namespace tessera::compiler::ir {
namespace {

bool is_stage_kind(NodeKind kind) {
    return kind == NodeKind::Stage || kind == NodeKind::Stage3D;
}

} // namespace

void validate_stage_children(ValidationContext& context, const Node& node) {
    for (const Node& child : node.children) {
        if (node.kind == NodeKind::Stage || node.kind == NodeKind::Stage3D) {
            if (child.kind != NodeKind::Stage3D) {
                context.report("TESSERA_IR_STAGE",
                               "a " + std::string(node_kind_name(node.kind)) +
                                   " has Stage3D children only, not a " +
                                   std::string(node_kind_name(child.kind)),
                               child.source);
            }
        } else if (child.kind == NodeKind::Stage3D) {
            context.report("TESSERA_IR_STAGE",
                           "a Stage3D node belongs inside a Stage or another Stage3D",
                           child.source);
        }
    }
}

void validate_stage_node(ValidationContext& context, const Node& node) {
    validate_stage_children(context, node);
    if (!is_stage_kind(node.kind)) {
        return;
    }
    const std::string kind(node_kind_name(node.kind));
    if (node.kind == NodeKind::Stage) {
        if (!node.element.empty() || node.fallback || node.item_template || node.text) {
            context.report("TESSERA_IR_STAGE", "a Stage has props, style and Stage3D children only",
                           node.source);
        }
        return;
    }
    // Stage3D: a catalog element with typed props and nothing a 2D node has.
    if (!node.style.empty() || !node.events.empty() || node.text || node.key || node.condition ||
        node.loop || node.fallback || node.item_template || !node.component.empty() ||
        !node.mount.empty() || !node.provider.empty()) {
        context.report(
            "TESSERA_IR_STAGE",
            "a Stage3D carries `element`, props and Stage3D children only: no style, "
            "events, text, key, condition, loop or fallback (a 3D element is not a layout "
            "node)",
            node.source);
    }
    // Every prop that reads the clock is a frame expression: inside the grammar, at most 64 ops
    // per component. An array is a vector prop and is checked one component at a time.
    for (const auto& [name, value] : node.props) {
        if (!value) {
            continue;
        }
        const auto check = [&](const Expr& expr) {
            if (!reads_stage_clock(expr)) {
                return;
            }
            const FrameExprCheck result = check_frame_expr(expr);
            if (!result.ok) {
                context.report("TESSERA_IR_STAGE_FRAME", "prop `" + name + "`: " + result.problem,
                               node.source);
            }
        };
        if (value->kind == ExprKind::Array) {
            for (const ExprPtr& element : value->operands) {
                if (element) {
                    check(*element);
                }
            }
        } else {
            check(*value);
        }
    }
}

} // namespace tessera::compiler::ir

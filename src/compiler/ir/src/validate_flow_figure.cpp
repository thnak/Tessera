// SPDX-License-Identifier: MIT

// The FlowFigure node kinds (ADR-135, docs/specs/ir-v1.md section 3.9): a `FlowFigure` is a 2D box
// root that owns a data-only figure, a `FlowFigureItem` is one node, edge, task, step, cue or
// emphasis. The item catalog and its props are validated by lowering and by the figure builder,
// which see the spec; the IR checks the shape: who may contain whom, the closed item catalog, and
// what an item may not carry.

#include "validate_internal.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::ir {
namespace {

bool is_flow_figure_kind(NodeKind kind) {
    return kind == NodeKind::FlowFigure || kind == NodeKind::FlowFigureItem;
}

bool is_item_element(std::string_view element) {
    return element == "Node" || element == "Edge" || element == "Task" || element == "Step" ||
           element == "Cue" || element == "Emphasis";
}

} // namespace

void validate_flow_figure_children(ValidationContext& context, const Node& node) {
    for (const Node& child : node.children) {
        if (node.kind == NodeKind::FlowFigure) {
            if (child.kind != NodeKind::FlowFigureItem) {
                context.report("TESSERA_IR_FLOWFIGURE",
                               "a FlowFigure has FlowFigureItem children only, not a " +
                                   std::string(node_kind_name(child.kind)),
                               child.source);
            } else if (child.element == "Step") {
                context.report("TESSERA_IR_FLOWFIGURE",
                               "a Step is written inside a Task, not directly inside a FlowFigure",
                               child.source);
            }
        } else if (node.kind == NodeKind::FlowFigureItem) {
            if (node.element == "Task") {
                if (child.kind != NodeKind::FlowFigureItem || child.element != "Step") {
                    context.report("TESSERA_IR_FLOWFIGURE", "a Task has Step children only",
                                   child.source);
                }
            } else {
                context.report("TESSERA_IR_FLOWFIGURE",
                               "only a Task has children; a " + node.element + " is a leaf item",
                               child.source);
            }
        } else if (child.kind == NodeKind::FlowFigureItem) {
            context.report("TESSERA_IR_FLOWFIGURE", "a FlowFigureItem belongs inside a FlowFigure",
                           child.source);
        }
    }
}

void validate_flow_figure_node(ValidationContext& context, const Node& node) {
    validate_flow_figure_children(context, node);
    if (!is_flow_figure_kind(node.kind)) {
        return;
    }
    if (node.kind == NodeKind::FlowFigure) {
        // The root is an ordinary 2D box (props and style, like a Stage), but it has no own
        // element id, text or child shape other than the items checked above.
        if (!node.element.empty() || node.fallback || node.item_template || node.text) {
            context.report("TESSERA_IR_FLOWFIGURE",
                           "a FlowFigure has props, style and FlowFigureItem children only",
                           node.source);
        }
        return;
    }
    // FlowFigureItem: one item of the closed catalog, with literal props and nothing a 2D node has.
    if (!is_item_element(node.element)) {
        context.report("TESSERA_IR_FLOWFIGURE",
                       "`" + node.element +
                           "` is not a flow figure item (Node, Edge, Task, Step, Cue, Emphasis)",
                       node.source);
    }
    if (!node.style.empty() || !node.events.empty() || node.text || node.key || node.condition ||
        node.loop || node.fallback || node.item_template || !node.component.empty() ||
        !node.mount.empty() || !node.provider.empty()) {
        context.report(
            "TESSERA_IR_FLOWFIGURE",
            "a FlowFigureItem carries `element`, literal props and (for a Task) Step children "
            "only: no style, events, text, key, condition, loop or fallback (an item is data, not "
            "a scene node)",
            node.source);
    }
}

} // namespace tessera::compiler::ir

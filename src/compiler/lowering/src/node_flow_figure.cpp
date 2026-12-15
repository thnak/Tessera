// SPDX-License-Identifier: MIT

// ADR-135: the TSX front end of the declarative motion figure. `<FlowFigure>` lowers to an IR
// `FlowFigure` node (a 2D box root) and every item written inside it to a `FlowFigureItem` whose
// `element` names the item kind (`Node`, `Edge`, `Task`, `Step`, `Cue`, `Emphasis`). The figure is
// data the build compiles to `FlowFigureBuilder` calls, so:
// - props are literals only (no run-time expressions, no spreads): an item has no evaluation site
//   in the generated base;
// - the children are parsed by hand rather than through the generic node walker, because the item
//   catalog is closed and its containment (a Step belongs to a Task) has no scene-node analogue; a
//   text run, conditional or fragment would otherwise silently become ordinary content inside a
//   data-only figure.
// This mirrors the Stage front end (node_stage.cpp), which is data-shaped for the same reasons.

#include "flow_figure_prop_checks.hpp"
#include "node_lowering_internal.hpp"
#include "tessera/compiler/lowering/source_span.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::lowering::internal {
namespace {

struct FlowElementSpec {
    std::string_view tag;     // the TSX tag (`FlowNode`)
    std::string_view element; // the IR `element` value (`Node`); empty for the root
    std::span<const FlowPropSpec> props;
};

constexpr FlowPropSpec kFigureProps[] = {
    {"width", FlowPropType::Number, false},
    {"height", FlowPropType::Number, false},
    {"hold", FlowPropType::Number, false},
    {"duration", FlowPropType::Number, false},
};

constexpr FlowPropSpec kNodeProps[] = {
    {"id", FlowPropType::String, true},        {"x", FlowPropType::Number, true},
    {"y", FlowPropType::Number, true},         {"width", FlowPropType::Number, true},
    {"height", FlowPropType::Number, true},    {"label", FlowPropType::String, false},
    {"image", FlowPropType::String, false},    {"vector", FlowPropType::String, false},
    {"gradient", FlowPropType::String, false}, {"stops", FlowPropType::Stops, false},
    {"pattern", FlowPropType::String, false},  {"patternSize", FlowPropType::Number, false},
    {"angle", FlowPropType::Number, false},    {"cx", FlowPropType::Number, false},
    {"cy", FlowPropType::Number, false},       {"rx", FlowPropType::Number, false},
    {"ry", FlowPropType::Number, false},
};

constexpr FlowPropSpec kEdgeProps[] = {
    {"id", FlowPropType::String, false},        {"from", FlowPropType::String, true},
    {"to", FlowPropType::String, true},         {"route", FlowPropType::String, false},
    {"dashOn", FlowPropType::Number, false},    {"dashOff", FlowPropType::Number, false},
    {"waypoints", FlowPropType::Points, false},
};

constexpr FlowPropSpec kTaskProps[] = {
    {"label", FlowPropType::String, false},
    {"start", FlowPropType::Number, false},
};

constexpr FlowPropSpec kStepProps[] = {
    {"at", FlowPropType::String, true},
    {"hold", FlowPropType::Number, false},
    {"travel", FlowPropType::Number, false},
    {"via", FlowPropType::String, false},
};

constexpr FlowPropSpec kCueProps[] = {
    {"target", FlowPropType::String, false},    {"text", FlowPropType::String, false},
    {"begin", FlowPropType::Number, false},     {"end", FlowPropType::Number, false},
    {"placement", FlowPropType::String, false},
};

constexpr FlowPropSpec kEmphasisProps[] = {
    {"target", FlowPropType::String, true},
    {"kind", FlowPropType::String, false},
    {"begin", FlowPropType::Number, false},
    {"end", FlowPropType::Number, false},
};

constexpr FlowElementSpec kFigureSpec{"FlowFigure", "", kFigureProps};
constexpr FlowElementSpec kElementSpecs[] = {
    {"FlowNode", "Node", kNodeProps}, {"FlowEdge", "Edge", kEdgeProps},
    {"FlowTask", "Task", kTaskProps}, {"FlowStep", "Step", kStepProps},
    {"FlowCue", "Cue", kCueProps},    {"FlowEmphasis", "Emphasis", kEmphasisProps},
};

const FlowElementSpec* find_spec(std::string_view tag) {
    if (tag == kFigureSpec.tag) {
        return &kFigureSpec;
    }
    for (const FlowElementSpec& spec : kElementSpecs) {
        if (spec.tag == tag) {
            return &spec;
        }
    }
    return nullptr;
}

bool is_blank_text(const jsx::JsxNode& node) {
    for (const char c : node.text) {
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
            return false;
        }
    }
    return true;
}

constexpr std::string_view kRoutes[] = {"straight", "orthogonal", "curved", "smooth"};
constexpr std::string_view kPlacements[] = {"above", "below", "left", "right"};
constexpr std::string_view kEmphasisKinds[] = {"ring", "highlight"};
constexpr std::string_view kGradientShapes[] = {"linear", "radial"};

ir::ExprPtr lower_prop_value(NodeState& state, const FlowPropSpec& spec, std::string_view element,
                             const jsx::JsxAttribute& attribute) {
    ir::ExprPtr value;
    switch (attribute.kind) {
    case jsx::JsxAttrKind::Flag:
        value = ir::make_literal(true);
        break;
    case jsx::JsxAttrKind::String:
        value = ir::make_literal(attribute.string_value);
        break;
    case jsx::JsxAttrKind::Expression:
        if (!attribute.expr) {
            fail_node(state, "TESSERA_IR_MALFORMED", "an attribute has no expression",
                      attribute.span);
            return nullptr;
        }
        value = lower_node_expression(state, *attribute.expr);
        break;
    case jsx::JsxAttrKind::Spread:
        fail_node(state, "TESSERA_FLOWFIGURE_UNSUPPORTED",
                  "a spread cannot set the props of a flow figure element; write each prop literal",
                  attribute.span);
        return nullptr;
    }
    if (!value || !check_prop_type(state, spec, element, *value, attribute.span)) {
        return nullptr;
    }
    return value;
}

bool lower_item_attributes(NodeState& state, const jsx::JsxNode& element,
                           const FlowElementSpec& spec, ir::Node& node) {
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        const FlowPropSpec* prop = nullptr;
        for (const FlowPropSpec& candidate : spec.props) {
            if (candidate.name == attribute.name) {
                prop = &candidate;
                break;
            }
        }
        if (prop == nullptr) {
            fail_node(state, "TESSERA_FLOWFIGURE_UNKNOWN_PROP",
                      "`<" + element.tag + ">` has no prop `" + attribute.name + "`",
                      attribute.span, "see docs/specs/ir-v1.md section 3.9 for the item props");
            return false;
        }
        ir::ExprPtr value = lower_prop_value(state, *prop, element.tag, attribute);
        if (!value) {
            return false;
        }
        bool ok = true;
        if (element.tag == "FlowEdge" && attribute.name == "route") {
            ok = check_enum(state, element.tag, attribute.name, *value, kRoutes, attribute.span);
        } else if (element.tag == "FlowCue" && attribute.name == "placement") {
            ok =
                check_enum(state, element.tag, attribute.name, *value, kPlacements, attribute.span);
        } else if (element.tag == "FlowNode" && attribute.name == "gradient") {
            ok = check_enum(state, element.tag, attribute.name, *value, kGradientShapes,
                            attribute.span);
        } else if (element.tag == "FlowEmphasis" && attribute.name == "kind") {
            ok = check_enum(state, element.tag, attribute.name, *value, kEmphasisKinds,
                            attribute.span);
        }
        if (!ok) {
            return false;
        }
        node.props[attribute.name] = std::move(value);
    }
    return true;
}

bool lower_root_attributes(NodeState& state, const jsx::JsxNode& element, ir::Node& node) {
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        const FlowPropSpec* prop = nullptr;
        for (const FlowPropSpec& candidate : kFigureProps) {
            if (candidate.name == attribute.name) {
                prop = &candidate;
                break;
            }
        }
        if (prop != nullptr) {
            ir::ExprPtr value = lower_prop_value(state, *prop, element.tag, attribute);
            if (!value) {
                return false;
            }
            node.props[attribute.name] = std::move(value);
            continue;
        }
        // The box props of the root: className, style, id, aria-*, and so on, borrowed from View
        // exactly as the Stage root borrows them.
        const schema::ElementRow* view = schema::find_element("View");
        ElementInfo info{view, ir::NodeKind::FlowFigure, false, {}, {}, {}, {}, {}};
        if (!lower_box_attribute(state, info, attribute, node, element.span)) {
            return false;
        }
    }
    return true;
}

bool check_required(NodeState& state, const jsx::JsxNode& element, const FlowElementSpec& spec,
                    const ir::Node& node) {
    for (const FlowPropSpec& prop : spec.props) {
        if (prop.required && node.props.find(std::string(prop.name)) == node.props.end()) {
            fail_node(state, "TESSERA_FLOWFIGURE_MISSING_PROP",
                      "`<" + element.tag + ">` needs `" + std::string(prop.name) + "`",
                      element.tag_span);
            return false;
        }
    }
    return true;
}

bool allowed_child(std::string_view parent, std::string_view child) {
    if (parent == "FlowFigure") {
        return child == "FlowNode" || child == "FlowEdge" || child == "FlowTask" ||
               child == "FlowCue" || child == "FlowEmphasis";
    }
    if (parent == "FlowTask") {
        return child == "FlowStep";
    }
    return false;
}

std::optional<ir::Node> build_item(NodeState& state, const jsx::JsxNode& element,
                                   std::string_view parent);
bool lower_children(NodeState& state, const jsx::JsxNode& element, std::string_view parent,
                    ir::Node& node);

// One item and its subtree. Containment is checked here against the parent tag, so the closed
// catalog lives in one predicate (`allowed_child`) instead of being re-derived at each level.
// The gradient props are one authored fill, so their combination is checked together: `stops`
// belongs to `gradient`, `angle` only sizes a linear ramp, `cx`/`cy`/`rx`/`ry` only size a
// radial one. Defaults live in FlowGradientFill, so an absent geometry prop emits nothing.
bool check_gradient_props(NodeState& state, const jsx::JsxNode& element, const ir::Node& node) {
    const bool has_gradient = node.props.contains("gradient");
    const bool radial = has_gradient && [&] {
        std::string_view text;
        return literal_string(*node.props.at("gradient"), text) && text == "radial";
    }();
    auto bad = [&](std::string_view message) {
        fail_node(state, "TESSERA_FLOWFIGURE_BAD_VALUE",
                  "`<" + element.tag + ">` " + std::string(message), element.tag_span);
        return false;
    };
    if (has_gradient && !node.props.contains("stops")) {
        return bad("needs `stops` with its `gradient`");
    }
    if (!has_gradient && node.props.contains("stops")) {
        return bad("has `stops` without a `gradient`");
    }
    if (!has_gradient) {
        return true;
    }
    if (radial && node.props.contains("angle")) {
        return bad("takes `angle` only on a linear gradient");
    }
    if (!radial) {
        for (const char* name : {"cx", "cy", "rx", "ry"}) {
            if (node.props.contains(name)) {
                return bad(std::string("takes `") + name + "` only on a radial gradient");
            }
        }
    }
    return true;
}

bool lower_item_into(NodeState& state, const jsx::JsxNode& element, std::string_view parent,
                     ir::Node& node) {
    const FlowElementSpec* spec = find_spec(element.tag);
    if (spec == nullptr || spec->element.empty()) {
        fail_node(state, "TESSERA_FLOWFIGURE_UNKNOWN_ELEMENT",
                  "`<" + element.tag + ">` is not a flow figure item", element.tag_span);
        return false;
    }
    if (!allowed_child(parent, element.tag)) {
        fail_node(state, "TESSERA_FLOWFIGURE_BAD_CHILD",
                  "`<" + element.tag + ">` is not allowed inside `<" + std::string(parent) + ">`",
                  element.tag_span,
                  element.tag == "FlowStep" ? "a Step is written inside a Task" : "");
        return false;
    }
    node.kind = ir::NodeKind::FlowFigureItem;
    node.id = next_node_id(state);
    node.source = to_source_span(state.context.source_map, element.span, state.context.file);
    node.element = std::string(spec->element);
    if (!lower_item_attributes(state, element, *spec, node) ||
        !check_required(state, element, *spec, node) ||
        (element.tag == "FlowNode" && !check_gradient_props(state, element, node))) {
        return false;
    }
    return lower_children(state, element, element.tag, node);
}

std::optional<ir::Node> build_item(NodeState& state, const jsx::JsxNode& element,
                                   std::string_view parent) {
    ir::Node node;
    if (!lower_item_into(state, element, parent, node)) {
        return std::nullopt;
    }
    return node;
}

// The one child walk for the root and every item level, as Stage has: text, fragments and
// expression containers are rejected with their own message, and an element is checked against the
// closed catalog and the parent containment before it is lowered.
bool lower_children(NodeState& state, const jsx::JsxNode& element, std::string_view parent,
                    ir::Node& node) {
    for (const jsx::JsxPtr& child : element.children) {
        if (!child) {
            continue;
        }
        switch (child->kind) {
        case jsx::JsxKind::Text:
            if (!is_blank_text(*child)) {
                fail_node(state, "TESSERA_FLOWFIGURE_BAD_CHILD",
                          "text is not allowed inside `<" + element.tag + ">`", child->span,
                          "a flow figure is data: use the `label` and `text` props");
                return false;
            }
            break;
        case jsx::JsxKind::ExprContainer:
            if (child->expr) {
                fail_node(state, "TESSERA_FLOWFIGURE_DYNAMIC_CHILD",
                          "conditional and repeated flow figure items are not available; write the "
                          "items as static data",
                          child->span);
                return false;
            }
            break;
        case jsx::JsxKind::Fragment:
            fail_node(state, "TESSERA_FLOWFIGURE_BAD_CHILD",
                      "a fragment is not allowed inside a flow figure", child->span);
            return false;
        case jsx::JsxKind::Element: {
            if (child->tag == "FlowFigure") {
                fail_node(state, "TESSERA_FLOWFIGURE_NESTED",
                          "a `<FlowFigure>` cannot contain a `<FlowFigure>`", child->span);
                return false;
            }
            if (find_spec(child->tag) == nullptr) {
                fail_node(state, "TESSERA_FLOWFIGURE_UNKNOWN_ELEMENT",
                          "`<" + child->tag + ">` is not a flow figure element", child->span,
                          "the item elements are FlowNode, FlowEdge, FlowTask, FlowStep, FlowCue "
                          "and FlowEmphasis");
                return false;
            }
            if (!allowed_child(parent, child->tag)) {
                fail_node(state, "TESSERA_FLOWFIGURE_BAD_CHILD",
                          "`<" + child->tag + ">` is not allowed inside `<" +
                              std::string(element.tag) + ">`",
                          child->span,
                          child->tag == "FlowStep" ? "a Step is written inside a Task" : "");
                return false;
            }
            std::optional<ir::Node> lowered = build_item(state, *child, parent);
            if (!lowered) {
                return false;
            }
            node.children.push_back(std::move(*lowered));
            break;
        }
        }
    }
    return true;
}

std::optional<ir::Node> lower_figure(NodeState& state, const jsx::JsxNode& element) {
    ir::Node node;
    node.kind = ir::NodeKind::FlowFigure;
    node.id = next_node_id(state);
    node.source = to_source_span(state.context.source_map, element.span, state.context.file);
    if (!lower_root_attributes(state, element, node) ||
        !lower_children(state, element, "FlowFigure", node)) {
        return std::nullopt;
    }
    return node;
}

} // namespace

bool is_flow_figure_tag(std::string_view tag) {
    return find_spec(tag) != nullptr;
}

bool is_flow_figure_element(const NodeState& state, const jsx::JsxNode& element) {
    if (element.kind != jsx::JsxKind::Element || element.tag != "FlowFigure") {
        return false;
    }
    for (const ComponentRef& reference : state.context.component_refs) {
        if (reference.name == element.tag) {
            return false; // a component of the file named FlowFigure shadows the library element
        }
    }
    return true;
}

std::optional<ir::Node> lower_flow_figure_node(NodeState& state, const jsx::JsxNode& element) {
    return lower_figure(state, element);
}

} // namespace tessera::compiler::lowering::internal

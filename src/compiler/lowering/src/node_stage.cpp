// SPDX-License-Identifier: MIT

// ADR-126: the TSX front end of the Stage element catalog. `<Stage>` lowers to an IR `Stage` node
// and every element inside it to a `Stage3D` node named by its catalog id (src/stage/
// stage_elements.json, the single table). The checks here are the front-end diagnostics of the ADR:
// the required alt text, unknown elements and props, literal ranges, the allowed children, the
// rotation/quaternion conflict and the frame-expression grammar. Nothing here touches the scene:
// the builder validates the same tree again when it is built (a generative UI source reaches it
// without this front end).

#include "node_lowering_internal.hpp"
#include "tessera/compiler/ir/frame_expr.hpp"
#include "tessera/compiler/lowering/source_span.hpp"
#include "tessera/stage/catalog.hpp"

#include <cmath>
#include <string>
#include <utility>
#include <variant>

namespace tessera::compiler::lowering::internal {
namespace {

namespace stg = tessera::stage;

bool is_blank_text(const jsx::JsxNode& node) {
    for (const char c : node.text) {
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
            return false;
        }
    }
    return true;
}

std::size_t component_count(stg::PropType type) {
    switch (type) {
    case stg::PropType::vec2:
        return 2;
    case stg::PropType::vec3:
        return 3;
    case stg::PropType::vec4:
    case stg::PropType::quaternion:
        return 4;
    default:
        return 1;
    }
}

bool literal_number(const ir::Expr& e, double& out) {
    // A negative literal is written `-1`: a unary minus over a number literal, folded for the range
    // check.
    if (e.kind == ir::ExprKind::Unary && e.op == "-" && e.operands.size() == 1 && e.operands[0]) {
        double inner = 0.0;
        if (literal_number(*e.operands[0], inner)) {
            out = -inner;
            return true;
        }
        return false;
    }
    if (e.kind != ir::ExprKind::Literal) {
        return false;
    }
    if (const auto* i = std::get_if<std::int64_t>(&e.literal)) {
        out = static_cast<double>(*i);
        return true;
    }
    if (const auto* d = std::get_if<double>(&e.literal)) {
        out = *d;
        return true;
    }
    return false;
}

// Reports an out of range or mistyped literal; non-literal values are checked when built.
bool check_literal(NodeState& state, const stg::PropSpec& spec, const std::string& element,
                   const ir::Expr& value, jsx::Span span) {
    const std::string where = "prop `" + std::string(spec.name) + "` of `<" + element + ">`";
    const auto in_range = [&](double v) {
        return std::isfinite(v) && v >= spec.min && v <= spec.max;
    };
    switch (spec.type) {
    case stg::PropType::number: {
        double v = 0.0;
        if (value.kind == ir::ExprKind::Literal && !literal_number(value, v)) {
            fail_node(state, "TESSERA_STAGE_PROP_TYPE", where + " expects a number", span);
            return false;
        }
        if (literal_number(value, v) && !in_range(v)) {
            fail_node(state, "TESSERA_STAGE_BAD_RANGE",
                      where + " is outside " + std::to_string(spec.min) + " to " +
                          std::to_string(spec.max),
                      span);
            return false;
        }
        return true;
    }
    case stg::PropType::boolean:
        if (value.kind == ir::ExprKind::Literal && !std::holds_alternative<bool>(value.literal)) {
            fail_node(state, "TESSERA_STAGE_PROP_TYPE", where + " expects true or false", span);
            return false;
        }
        return true;
    case stg::PropType::vec2:
    case stg::PropType::vec3:
    case stg::PropType::vec4:
    case stg::PropType::quaternion: {
        const std::size_t n = component_count(spec.type);
        if (value.kind != ir::ExprKind::Array) {
            return true; // a reference to a list: checked when built
        }
        if (value.operands.size() != n) {
            fail_node(state, "TESSERA_STAGE_PROP_TYPE",
                      where + " expects an array of " + std::to_string(n) + " numbers", span);
            return false;
        }
        for (const ir::ExprPtr& part : value.operands) {
            double v = 0.0;
            if (part && part->kind == ir::ExprKind::Literal && !literal_number(*part, v)) {
                fail_node(state, "TESSERA_STAGE_PROP_TYPE", where + " holds numbers", span);
                return false;
            }
            if (part && literal_number(*part, v) && !in_range(v)) {
                fail_node(state, "TESSERA_STAGE_BAD_RANGE",
                          where + " has a component outside " + std::to_string(spec.min) + " to " +
                              std::to_string(spec.max),
                          span);
                return false;
            }
        }
        return true;
    }
    case stg::PropType::tier: {
        if (value.kind != ir::ExprKind::Literal) {
            return true;
        }
        stg::Tier tier{};
        double v = 0.0;
        const auto* text = std::get_if<std::string>(&value.literal);
        const bool ok = text != nullptr ? stg::parse_tier(*text, tier)
                                        : (literal_number(value, v) && v >= 0.0 && v <= 3.0 &&
                                           v == std::floor(v));
        if (!ok) {
            fail_node(state, "TESSERA_STAGE_BAD_RANGE",
                      where + " is poster, low, standard, high or 0 to 3", span);
        }
        return ok;
    }
    case stg::PropType::text:
        if (const auto* text = std::get_if<std::string>(&value.literal);
            value.kind == ir::ExprKind::Literal && text != nullptr &&
            static_cast<double>(text->size()) > spec.max) {
            fail_node(state, "TESSERA_STAGE_BAD_RANGE",
                      where + " is longer than " + std::to_string(static_cast<int>(spec.max)) +
                          " bytes",
                      span);
            return false;
        }
        return true;
    default:
        return true;
    }
}

// Frame expression grammar: a prop that reads the clock stays inside ir::check_frame_expr.
bool check_frame(NodeState& state, const stg::PropSpec& spec, const std::string& element,
                 const ir::Expr& value, jsx::Span span) {
    if (!ir::reads_stage_clock(value)) {
        return true;
    }
    const std::string where = "prop `" + std::string(spec.name) + "` of `<" + element + ">`";
    const bool numeric = spec.type == stg::PropType::number ||
                         spec.type == stg::PropType::boolean || component_count(spec.type) > 1;
    if (!numeric) {
        fail_node(state, "TESSERA_STAGE_FRAME_EXPR",
                  where + " is not numeric and cannot read the clock", span);
        return false;
    }
    const auto check = [&](const ir::Expr& part) {
        const ir::FrameExprCheck result = ir::check_frame_expr(part);
        if (!result.ok) {
            fail_node(state, "TESSERA_STAGE_FRAME_EXPR", where + ": " + result.problem, span,
                      "frame expressions are pure arithmetic over the clock; stateful per-frame "
                      "logic belongs in the developer class (ADR-090)");
        }
        return result.ok;
    };
    if (value.kind == ir::ExprKind::Array) {
        for (const ir::ExprPtr& part : value.operands) {
            if (part && !check(*part)) {
                return false;
            }
        }
        return true;
    }
    return check(value);
}

ir::ExprPtr lower_prop_value(NodeState& state, const stg::PropSpec& spec,
                             const std::string& element, const jsx::JsxAttribute& attribute) {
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
        value = lower_node_expression(state, *attribute.expr, true);
        break;
    case jsx::JsxAttrKind::Spread:
        fail_node(state, "TESSERA_STAGE_UNKNOWN_PROP",
                  "a spread cannot set the props of a Stage element; write each prop",
                  attribute.span);
        return nullptr;
    }
    if (!value) {
        return nullptr;
    }
    if (!check_literal(state, spec, element, *value, attribute.span) ||
        !check_frame(state, spec, element, *value, attribute.span)) {
        return nullptr;
    }
    return value;
}

bool lower_stage_children(NodeState& state, const jsx::JsxNode& element,
                          const stg::ElementSpec& parent, ir::Node& node);

bool lower_attributes_of(NodeState& state, const jsx::JsxNode& element,
                         const stg::ElementSpec& spec, ir::Node& node, bool root) {
    for (const jsx::JsxAttribute& attribute : element.attributes) {
        const stg::PropSpec* prop = stg::find_prop(spec, attribute.name);
        if (prop != nullptr) {
            ir::ExprPtr value = lower_prop_value(state, *prop, element.tag, attribute);
            if (!value) {
                return false;
            }
            node.props[attribute.name] = std::move(value);
            continue;
        }
        if (root) {
            // The box props of the Stage element: className, style, id, aria-*, and so on.
            const schema::ElementRow* view = schema::find_element("View");
            ElementInfo info{view, ir::NodeKind::Stage, false, {}, {}, {}, {}, {}};
            if (!lower_box_attribute(state, info, attribute, node, element.span)) {
                return false;
            }
            continue;
        }
        const bool event = attribute.name.size() > 2 && attribute.name[0] == 'o' &&
                           attribute.name[1] == 'n' && attribute.name[2] >= 'A' &&
                           attribute.name[2] <= 'Z';
        if (event || attribute.name == "key" || attribute.name == "ref") {
            fail_node(state, "TESSERA_STAGE_UNSUPPORTED",
                      "`" + attribute.name +
                          "` on a 3D element is not available yet: pointer "
                          "events, keys and refs of Stage elements arrive with the Stage host",
                      attribute.span);
            return false;
        }
        fail_node(state, "TESSERA_STAGE_UNKNOWN_PROP",
                  "`<" + element.tag + ">` has no prop `" + attribute.name + "`", attribute.span,
                  "see src/stage/stage_elements.json for the props of each element");
        return false;
    }
    return true;
}

bool check_required(NodeState& state, const jsx::JsxNode& element, const stg::ElementSpec& spec,
                    const ir::Node& node) {
    for (const stg::PropSpec& prop : spec.props) {
        if (prop.required && node.props.find(std::string(prop.name)) == node.props.end()) {
            if (prop.name == "alt") {
                fail_node(state, "TESSERA_STAGE_ALT",
                          "a `<Stage>` needs `alt`: the text alternative a screen reader reads",
                          element.tag_span, "add alt=\"A red box on a table\"");
            } else {
                fail_node(state, "TESSERA_STAGE_MISSING_PROP",
                          "`<" + element.tag + ">` needs `" + std::string(prop.name) + "`",
                          element.tag_span);
            }
            return false;
        }
    }
    if (node.props.count("rotation") != 0 && node.props.count("quaternion") != 0) {
        fail_node(state, "TESSERA_STAGE_ROTATION_CONFLICT",
                  "set either `rotation` or `quaternion` on `<" + element.tag + ">`, not both",
                  element.tag_span);
        return false;
    }
    return true;
}

std::optional<ir::Node> lower_element(NodeState& state, const jsx::JsxNode& element,
                                      const stg::ElementSpec* parent) {
    const stg::ElementSpec* spec = stg::find_element(element.tag);
    if (spec == nullptr) {
        fail_node(state, "TESSERA_STAGE_UNKNOWN_ELEMENT",
                  "`<" + element.tag + ">` is not a Stage element", element.tag_span,
                  "the Stage catalog is src/stage/stage_elements.json");
        return std::nullopt;
    }
    if (parent != nullptr) {
        if (spec->role == stg::ElementRole::root) {
            fail_node(state, "TESSERA_STAGE_NESTED", "a `<Stage>` cannot contain a `<Stage>`",
                      element.tag_span);
            return std::nullopt;
        }
        if (!stg::child_allowed(*parent, *spec)) {
            fail_node(state, "TESSERA_STAGE_BAD_CHILD",
                      "`<" + element.tag + ">` is not allowed inside `<" + std::string(parent->id) +
                          ">`",
                      element.tag_span);
            return std::nullopt;
        }
    }
    ir::Node node;
    node.kind = parent == nullptr ? ir::NodeKind::Stage : ir::NodeKind::Stage3D;
    node.id = next_node_id(state);
    node.source = to_source_span(state.context.source_map, element.span, state.context.file);
    if (parent != nullptr) {
        node.element = std::string(spec->id);
    }
    if (!lower_attributes_of(state, element, *spec, node, parent == nullptr) ||
        !check_required(state, element, *spec, node) ||
        !lower_stage_children(state, element, *spec, node)) {
        return std::nullopt;
    }
    return node;
}

bool lower_stage_children(NodeState& state, const jsx::JsxNode& element,
                          const stg::ElementSpec& parent, ir::Node& node) {
    for (const jsx::JsxPtr& child : element.children) {
        if (!child) {
            continue;
        }
        switch (child->kind) {
        case jsx::JsxKind::Text:
            if (!is_blank_text(*child)) {
                fail_node(state, "TESSERA_STAGE_BAD_CHILD",
                          "text is not allowed inside `<" + element.tag + ">`", child->span);
                return false;
            }
            break;
        case jsx::JsxKind::ExprContainer:
            if (child->expr) {
                fail_node(state, "TESSERA_STAGE_DYNAMIC_CHILD",
                          "conditional and repeated 3D elements are not available yet; use "
                          "`<TierGate>` for tier specific content and `visible` to hide an element",
                          child->span);
                return false;
            }
            break;
        case jsx::JsxKind::Fragment:
            fail_node(state, "TESSERA_STAGE_BAD_CHILD", "a fragment is not allowed inside a Stage",
                      child->span);
            return false;
        case jsx::JsxKind::Element: {
            std::optional<ir::Node> lowered = lower_element(state, *child, &parent);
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

} // namespace

bool is_stage_element(const NodeState& state, const jsx::JsxNode& element) {
    if (element.kind != jsx::JsxKind::Element || element.tag != "Stage") {
        return false;
    }
    for (const ComponentRef& reference : state.context.component_refs) {
        if (reference.name == element.tag) {
            return false; // a component of the file named Stage shadows the library element
        }
    }
    return true;
}

std::optional<ir::Node> lower_stage_node(NodeState& state, const jsx::JsxNode& element) {
    return lower_element(state, element, nullptr);
}

} // namespace tessera::compiler::lowering::internal

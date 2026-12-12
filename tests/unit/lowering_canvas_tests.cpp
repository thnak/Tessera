// SPDX-License-Identifier: MIT
//
// Canvas intrinsic lowering (P18, docs/design/canvas-seam.md section 5): `<Canvas>` lowers to
// a leaf IR node of kind Canvas with the View event set (pointer/wheel/focus reach it like
// any View), `label` as its only element prop, and ordinary box style. Children are rejected
// by the leaf rule; an unknown prop is rejected by the schema row.

#include "lowering_nodes_test_util.hpp"

namespace {

using namespace lowering_nodes_test;

void test_canvas_lowers_as_leaf_with_view_events() {
    const auto fixture = parse(component(
        "  const [n, setN] = useState<int>(0);\n",
        "<View>\n"
        "  <Canvas id=\"hero\" label=\"Hero animation\" style={{ width: 320, aspectRatio: \"16/9\" "
        "}}\n"
        "    onClick={() => setN(1)} onPointerMove={() => setN(2)} onWheel={() => setN(3)} />\n"
        "</View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a Canvas lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check(root.children.size() == 1, "one child");
    if (root.children.size() != 1) {
        return;
    }
    const ir::Node& canvas = root.children[0];
    check_eq(std::string(node_kind(canvas)), "Canvas", "the kind");
    check_eq(expr_text(canvas.props.at("label").get()),
             "{\"kind\":\"literal\",\"value\":\"Hero animation\"}", "Canvas label");
    check_eq(expr_text(canvas.style.at("width").get()),
             "{\"kind\":\"literal\",\"value\":\"320px\"}", "Canvas width is ordinary style");
    check(canvas.style.contains("aspect-ratio"), "Canvas aspect-ratio is ordinary style");
    check(canvas.events.contains("onClick"), "Canvas takes onClick (View event set)");
    check(canvas.events.contains("onPointerMove"), "Canvas takes onPointerMove");
    check(canvas.events.contains("onWheel"), "Canvas takes onWheel");
    check_eq(canvas.events.at("onClick"), "handler::1", "the click handler");
    check(canvas.children.empty(), "a Canvas is a leaf");
}

void test_canvas_children_are_rejected() {
    const auto fixture = parse(component("", "<Canvas><Text>x</Text></Canvas>"));
    const auto result = lower(*fixture);
    check(!result.has_value(), "a Canvas with children does not lower");
    check_eq(first_code(lower(*fixture)), "TESSERA_IR_UNSUPPORTED", "the leaf diagnostic");
}

void test_canvas_unknown_prop_is_rejected() {
    const auto fixture = parse(component("", "<Canvas src=\"hero.riv\" />"));
    check_eq(first_code(lower(*fixture)), "TESSERA_IR_UNKNOWN_PROP",
             "a Canvas has no src prop; content comes from a registered surface");
}

void test_canvas_label_expression_lowers() {
    const auto fixture = parse(component("", "<Canvas label={props.text} />", "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(),
          "an expression label lowers (codegen rejects its non-literal a11y name): " +
              describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    check_eq(expr_text(result->component.root.props.at("label").get()),
             "{\"kind\":\"ref\",\"id\":\"prop::text\"}", "the label expression");
}

} // namespace

int main() {
    test_canvas_lowers_as_leaf_with_view_events();
    test_canvas_children_are_rejected();
    test_canvas_unknown_prop_is_rejected();
    test_canvas_label_expression_lowers();
    return finish("lowering canvas tests");
}

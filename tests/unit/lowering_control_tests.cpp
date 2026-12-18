// SPDX-License-Identifier: MIT

// Slice 8 positive coverage: conditional children (`&&`, `?:`, null/false branches), `.map` list
// loops with keys and loop variables, and their composition with the slice 7 attributes, events
// and text runs.

#include "lowering_nodes_test_util.hpp"

namespace {

using namespace lowering_nodes_test;

std::string condition_text(const ir::Node& node) {
    return node.condition ? expr_text(node.condition.get()) : std::string("<none>");
}

std::string loop_text(const ir::Node& node) {
    if (!node.loop) {
        return "<none>";
    }
    return "item=" + node.loop->item + " index=" + node.loop->index +
           " source=" + expr_text(node.loop->source.get());
}

const ir::Node* only_child(const ir::Node& parent) {
    check(parent.children.size() == 1, "one child");
    return parent.children.size() == 1 ? &parent.children[0] : nullptr;
}

void test_guarded_conditional() {
    const auto fixture = parse(component("  const [flag, setFlag] = useState(true);\n",
                                         "<View>{flag && <Text>a</Text>}</View>"));
    const auto result = lower(*fixture);
    check(result.has_value(),
          "the guarded conditional lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node* child = only_child(result->component.root);
    if (child == nullptr) {
        return;
    }
    check_eq(std::string(node_kind(*child)), "Text", "the branch is a Text node");
    check_eq(child->id, "node::2", "the branch follows the root id");
    check_eq(condition_text(*child), "{\"kind\":\"ref\",\"id\":\"state::flag\"}",
             "`&&` sets the condition expression");
    check_eq(expr_text(child->text.get()), "{\"kind\":\"literal\",\"value\":\"a\"}",
             "the branch text is lowered normally");
}

void test_ternary_both_branches() {
    const auto fixture = parse(component("  const [flag, setFlag] = useState(true);\n",
                                         "<View>{flag ? <Text>a</Text> : <Text>b</Text>}</View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "the ternary lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check(root.children.size() == 2, "a two-element ternary is two sibling nodes");
    if (root.children.size() != 2) {
        return;
    }
    check_eq(root.children[0].id, "node::2", "the then branch gets the first id");
    check_eq(root.children[1].id, "node::3", "the else branch gets the next id");
    check_eq(condition_text(root.children[0]), "{\"kind\":\"ref\",\"id\":\"state::flag\"}",
             "the then condition is the test");
    check_eq(condition_text(root.children[1]),
             "{\"kind\":\"unary\",\"op\":\"!\",\"value\":{\"kind\":\"ref\",\"id\":"
             "\"state::flag\"}}",
             "the else condition is the negated test");
}

void test_ternary_nothing_branches() {
    const auto then_null = parse(component("  const [flag, setFlag] = useState(true);\n",
                                           "<View>{flag ? <Text>a</Text> : null}</View>"));
    const auto then_null_result = lower(*then_null);
    check(then_null_result.has_value(), "a null else branch lowers");
    if (then_null_result) {
        const ir::Node* child = only_child(then_null_result->component.root);
        if (child != nullptr) {
            check_eq(condition_text(*child), "{\"kind\":\"ref\",\"id\":\"state::flag\"}",
                     "the null branch adds no node");
        }
    }

    const auto else_null = parse(component("  const [flag, setFlag] = useState(true);\n",
                                           "<View>{flag ? null : <Text>b</Text>}</View>"));
    const auto else_null_result = lower(*else_null);
    check(else_null_result.has_value(), "a null then branch lowers");
    if (else_null_result) {
        const ir::Node* child = only_child(else_null_result->component.root);
        if (child != nullptr) {
            check_eq(condition_text(*child),
                     "{\"kind\":\"unary\",\"op\":\"!\",\"value\":{\"kind\":\"ref\",\"id\":"
                     "\"state::flag\"}}",
                     "a null then branch keeps the else node with the negated condition");
        }
    }

    const auto false_branch = parse(component("  const [flag, setFlag] = useState(true);\n",
                                              "<View>{flag ? <Text>a</Text> : false}</View>"));
    const auto false_result = lower(*false_branch);
    check(false_result.has_value(), "a false branch renders nothing");
    if (false_result) {
        check(false_result->component.root.children.size() == 1, "one node for the then branch");
    }
}

void test_loop_shape() {
    const auto fixture = parse(component(
        "",
        "<View>{props.rows.map((row) => <View key={row.id}><Text>{row.label}</Text></View>)}"
        "</View>",
        "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "the loop lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node* template_node = only_child(result->component.root);
    if (template_node == nullptr) {
        return;
    }
    check_eq(std::string(node_kind(*template_node)), "View", "the template is the loop node");
    check_eq(template_node->id, "node::2", "the template gets the next pre-order id");
    check_eq(loop_text(*template_node),
             "item=row index= source={\"kind\":\"ref\",\"id\":"
             "\"prop::rows\"}",
             "the loop binds the item and the source ref");
    check_eq(expr_text(template_node->key.get()), "{\"kind\":\"ref\",\"id\":\"row.id\"}",
             "the key attribute becomes the loop key");
    check(template_node->children.size() == 1, "the loop body is the template subtree");
    if (template_node->children.size() == 1) {
        check_eq(template_node->children[0].id, "node::3", "the loop body child id");
        check_eq(expr_text(template_node->children[0].text.get()),
                 "{\"kind\":\"template\",\"parts\":[{\"kind\":\"ref\",\"id\":\"row.label\"}]}",
                 "loop item fields are refs");
    }
}

// Issue #1533: the render `.map` keeps its loop shape when the value form exists beside it. A
// JSX element body is the render loop (source ref, key required); only a pure value body is the
// `listMap` value form, which `lowering_list_ops_tests` pins.
void test_render_map_stays_a_loop() {
    const auto fixture = parse(component(
        "", "<View>{props.rows.map((r) => (<Text key={r}>{r}</Text>))}</View>", "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "the render map lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node* template_node = only_child(result->component.root);
    if (template_node == nullptr) {
        return;
    }
    check(template_node->loop.has_value(), "a render map is a loop node");
    if (template_node->loop.has_value()) {
        check(template_node->loop->source != nullptr &&
                  template_node->loop->source->kind == ir::ExprKind::Ref,
              "the loop source is the list ref, not a value map");
    }
}

void test_loop_index() {
    const auto fixture = parse(
        component("",
                  "<View>{props.rows.map((row, index) => <View key={index}><Text>{row.label}</Text>"
                  "</View>)}</View>",
                  "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "the indexed loop lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node* template_node = only_child(result->component.root);
    if (template_node == nullptr) {
        return;
    }
    check_eq(loop_text(*template_node),
             "item=row index=index source={\"kind\":\"ref\",\"id\":"
             "\"prop::rows\"}",
             "the second callback parameter is the loop index");
    check_eq(expr_text(template_node->key.get()), "{\"kind\":\"ref\",\"id\":\"index\"}",
             "the index is usable in the key");
}

// Issue #830: a `.map` receiver may be a `filter`/`slice` of a list name, which is what a
// `useMemo(() => rows.filter(...))` desugars to once the local is inlined.
void test_derived_list_source() {
    const auto filter_fixture =
        parse(component("",
                        "<View>{props.rows.filter((row) => row.open).map((row) => "
                        "<View key={row.id}>{row.label}</View>)}</View>",
                        "props: P"));
    const auto filter_result = lower(*filter_fixture);
    check(filter_result.has_value(),
          "a `filter` source lowers: " + describe_errors(*filter_fixture, filter_result));
    if (filter_result) {
        const ir::Node* node = only_child(filter_result->component.root);
        if (node != nullptr && node->loop.has_value()) {
            check(node->loop->source->kind == ir::ExprKind::ListFilter,
                  "the loop source is the `listFilter` expression");
        } else {
            check(false, "a `filter` source produces a loop node");
        }
    }

    const auto slice_fixture =
        parse(component("",
                        "<View>{props.rows.slice(0, 3).map((row) => <View key={row.id}>{row.label}"
                        "</View>)}</View>",
                        "props: P"));
    const auto slice_result = lower(*slice_fixture);
    check(slice_result.has_value(),
          "a `slice` source lowers: " + describe_errors(*slice_fixture, slice_result));
    if (slice_result) {
        const ir::Node* node = only_child(slice_result->component.root);
        if (node != nullptr && node->loop.has_value()) {
            check(node->loop->source->kind == ir::ExprKind::ListSlice,
                  "the loop source is the `listSlice` expression");
        } else {
            check(false, "a `slice` source produces a loop node");
        }
    }

    const auto nested_fixture =
        parse(component("",
                        "<View>{props.rows.slice(0, 3).filter((row) => row.open).map((row) => "
                        "<View key={row.id}>{row.label}</View>)}</View>",
                        "props: P"));
    const auto nested_result = lower(*nested_fixture);
    check(nested_result.has_value(),
          "a `filter` of a `slice` lowers: " + describe_errors(*nested_fixture, nested_result));
    if (nested_result) {
        const ir::Node* node = only_child(nested_result->component.root);
        if (node != nullptr && node->loop.has_value()) {
            check(node->loop->source->kind == ir::ExprKind::ListFilter &&
                      node->loop->source->operands[0] != nullptr &&
                      node->loop->source->operands[0]->kind == ir::ExprKind::ListSlice,
                  "the loop source nests a `listSlice` inside a `listFilter`");
        } else {
            check(false, "a nested derivation produces a loop node");
        }
    }
}

// Issue #1533: a render loop may walk a spread or `Object.keys(map)`.
void test_render_loop_derived_sources() {
    const auto spread_fixture = parse(component(
        "",
        "<View>{[...props.rows, ...props.rows].map((row) => <View key={row.id}>{row.label}"
        "</View>)}</View>",
        "props: P"));
    const auto spread_result = lower(*spread_fixture);
    check(spread_result.has_value(),
          "a spread source lowers: " + describe_errors(*spread_fixture, spread_result));
    if (spread_result) {
        const ir::Node* node = only_child(spread_result->component.root);
        if (node != nullptr && node->loop.has_value() && node->loop->source != nullptr) {
            check(node->loop->source->kind == ir::ExprKind::ListConcat,
                  "the loop source is the `listConcat` expression");
        } else {
            check(false, "a spread source produces a loop node");
        }
    }

    const auto keys_fixture =
        parse(component("  const [m, setM] = useState<Record<string, string>>({ \"a\": \"b\" });\n",
                        "<View>{Object.keys(m).map((k) => <Text key={k}>{k}</Text>)}</View>"));
    const auto keys_result = lower(*keys_fixture);
    check(keys_result.has_value(),
          "an Object.keys source lowers: " + describe_errors(*keys_fixture, keys_result));
    if (keys_result) {
        const ir::Node* node = only_child(keys_result->component.root);
        if (node != nullptr && node->loop.has_value() && node->loop->source != nullptr) {
            check(node->loop->source->kind == ir::ExprKind::Call &&
                      node->loop->source->id == "mapKeys",
                  "the loop source is the `mapKeys` call");
        } else {
            check(false, "an Object.keys source produces a loop node");
        }
    }
}

void test_nested_loops_depth_two() {
    const auto fixture = parse(
        component("",
                  "<View>{props.rows.map((row) => <View key={row.id}>{row.children.map((child) => "
                  "<Text key={child.id}>{child.label}</Text>)}</View>)}</View>",
                  "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a depth-2 loop lowers: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node* outer = only_child(result->component.root);
    check(outer != nullptr && outer->loop.has_value(), "the outer node carries the loop");
    if (outer == nullptr || !outer->loop.has_value()) {
        return;
    }
    check_eq(outer->loop->item, "row", "outer loop item");
    const ir::Node* inner = outer->children.size() == 1 ? &outer->children[0] : nullptr;
    check(inner != nullptr, "the inner loop is the outer template's child");
    if (inner == nullptr) {
        return;
    }
    check_eq(std::string(node_kind(*inner)), "Text", "the inner loop node is the template");
    check_eq(loop_text(*inner),
             "item=child index= source={\"kind\":\"ref\",\"id\":\"row.children\"}",
             "the inner loop source reads the outer item");
    check_eq(expr_text(inner->key.get()), "{\"kind\":\"ref\",\"id\":\"child.id\"}",
             "the inner key reads the inner item");
    check_eq(inner->id, "node::3", "nested ids stay in source pre-order");
}

void test_ids_across_branches() {
    const auto fixture = parse(component(
        "  const [flag, setFlag] = useState(true);\n",
        "<View>{flag ? <View><Text>a</Text></View> : <View><Text>b</Text></View>}</View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a conditional with subtrees lowers");
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check(root.children.size() == 2, "two branch roots");
    if (root.children.size() != 2 || root.children[0].children.size() != 1 ||
        root.children[1].children.size() != 1) {
        check(false, "both branches keep their subtrees");
        return;
    }
    check_eq(root.children[0].id, "node::2", "then branch root id");
    check_eq(root.children[0].children[0].id, "node::3", "then branch subtree id");
    check_eq(root.children[1].id, "node::4", "else branch root id");
    check_eq(root.children[1].children[0].id, "node::5", "else branch subtree id");
}

void test_handlers_in_branches_are_not_reused() {
    const auto fixture =
        parse(component("  const [count, setCount] = useState<int>(0);\n"
                        "  const [flag, setFlag] = useState(true);\n",
                        "<View>{flag ? <Button onClick={() => setCount(1)}>A</Button> : "
                        "<Button onClick={() => setCount(2)}>B</Button>}</View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "handlers in both branches lower");
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check(root.children.size() == 2, "two branch nodes");
    if (root.children.size() != 2) {
        return;
    }
    check_eq(root.children[0].events.at("onClick"), "handler::1", "the then branch handler");
    check_eq(root.children[1].events.at("onClick"), "handler::2", "the else branch handler");
    check(result->component.handlers.size() == 2, "two handler records");
    if (result->component.handlers.size() == 2) {
        check_eq(expr_text(result->component.handlers[0].actions[0].value.get()),
                 "{\"kind\":\"literal\",\"value\":1}", "the then branch action");
        check_eq(expr_text(result->component.handlers[1].actions[0].value.get()),
                 "{\"kind\":\"literal\",\"value\":2}", "the else branch action");
    }
    check_eq(expr_text(root.children[0].props.at("label").get()),
             "{\"kind\":\"literal\",\"value\":\"A\"}", "attributes in a branch lower normally");
}

void test_conditional_inside_loop() {
    const auto fixture =
        parse(component("",
                        "<View>{props.rows.map((row) => <View key={row.id}>{row.open ? "
                        "<Text>{row.label}</Text> : null}</View>)}</View>",
                        "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a conditional inside a loop body lowers");
    if (!result) {
        return;
    }
    const ir::Node* outer = only_child(result->component.root);
    if (outer == nullptr || outer->children.size() != 1) {
        check(false, "the loop template has a conditional child");
        return;
    }
    const ir::Node& guarded = outer->children[0];
    check_eq(condition_text(guarded), "{\"kind\":\"ref\",\"id\":\"row.open\"}",
             "the condition reads the loop item");
    check_eq(expr_text(guarded.text.get()),
             "{\"kind\":\"template\",\"parts\":[{\"kind\":\"ref\",\"id\":\"row.label\"}]}",
             "the guarded text reads the loop item");
}

void test_loop_inside_conditional() {
    const auto fixture = parse(component(
        "  const [flag, setFlag] = useState(true);\n",
        "<View>{flag ? <View>{props.rows.map((row) => <Text key={row.id}>{row.label}</Text>)}"
        "</View> : null}</View>",
        "props: P"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a loop inside a conditional branch lowers");
    if (!result) {
        return;
    }
    const ir::Node* branch = only_child(result->component.root);
    if (branch == nullptr) {
        return;
    }
    check_eq(condition_text(*branch), "{\"kind\":\"ref\",\"id\":\"state::flag\"}",
             "the branch carries the condition");
    const ir::Node* loop = branch->children.size() == 1 ? &branch->children[0] : nullptr;
    check(loop != nullptr, "the loop is inside the branch");
    if (loop != nullptr) {
        check_eq(loop_text(*loop),
                 "item=row index= source={\"kind\":\"ref\",\"id\":\"prop::rows\"}",
                 "the nested loop is lowered");
    }
}

void test_map_render_loop_sources() {
    // Issue #1533: a render `.map` over a map state walks keys (mapKeys); Object.values(m)
    // walks the values (mapValues).
    const auto fixture = parse(
        component("  const [flags, setFlags] = useState<Record<string, int>>({ \"a\": 1 });\n",
                  "<View>{flags.map((k) => <Text key={k}>{k}</Text>)}\n"
                  "  {Object.values(flags).map((v) => <Text key={v}>{v}</Text>)}</View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "map render loops lower: " + describe_errors(*fixture, result));
    if (!result) {
        return;
    }
    const ir::Node& root = result->component.root;
    check(root.children.size() == 2, "two list templates");
    if (root.children.size() != 2) {
        return;
    }
    const ir::Node& by_key = root.children[0];
    const ir::Node& by_value = root.children[1];
    check(by_key.loop.has_value() &&
              expr_text(by_key.loop->source.get()).find("\"callee\":\"mapKeys\"") !=
                  std::string::npos,
          "a direct map .map source is mapKeys: " +
              (by_key.loop ? expr_text(by_key.loop->source.get()) : std::string("<none>")));
    check(by_value.loop.has_value() &&
              expr_text(by_value.loop->source.get()).find("\"callee\":\"mapValues\"") !=
                  std::string::npos,
          "an Object.values .map source is mapValues: " +
              (by_value.loop ? expr_text(by_value.loop->source.get()) : std::string("<none>")));
}

void test_text_conditional_stays_a_run() {
    const auto fixture = parse(component("  const [flag, setFlag] = useState(true);\n",
                                         "<View>{flag ? \"a\" : \"b\"}</View>"));
    const auto result = lower(*fixture);
    check(result.has_value(), "a text conditional lowers as a run expression");
    if (!result) {
        return;
    }
    const ir::Node* child = only_child(result->component.root);
    if (child == nullptr) {
        return;
    }
    check_eq(std::string(node_kind(*child)), "Text",
             "a text-only conditional stays a synthetic Text run");
    check_eq(expr_text(child->text.get()),
             "{\"kind\":\"template\",\"parts\":[{\"kind\":\"conditional\",\"test\":"
             "{\"kind\":\"ref\",\"id\":\"state::flag\"},\"then\":{\"kind\":\"literal\","
             "\"value\":\"a\"},\"else\":{\"kind\":\"literal\",\"value\":\"b\"}}]}",
             "the conditional expression is lowered by slice 5 as one template part");
}

} // namespace

int main() {
    test_guarded_conditional();
    test_ternary_both_branches();
    test_ternary_nothing_branches();
    test_loop_shape();
    test_render_map_stays_a_loop();
    test_loop_index();
    test_derived_list_source();
    test_render_loop_derived_sources();
    test_map_render_loop_sources();
    test_nested_loops_depth_two();
    test_ids_across_branches();
    test_handlers_in_branches_are_not_reused();
    test_conditional_inside_loop();
    test_loop_inside_conditional();
    test_text_conditional_stays_a_run();
    return finish("lowering control tests");
}

// SPDX-License-Identifier: MIT
//
// Dynamic IR fixture for the codegen tests: conditional branches, a keyed list and dynamic
// metadata.

#pragma once

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <cstdint>
#include <string>
#include <utility>

namespace tessera::test::codegen_dynamic {

namespace ir = tessera::compiler::ir;

inline ir::SourceSpan span(std::uint32_t offset, std::uint32_t length, std::uint32_t line,
                           std::uint32_t column) {
    return ir::SourceSpan{"ui/Dynamic.tsx", offset, length, line, column, line, column + length};
}

inline ir::ExprPtr integer(std::int64_t value) {
    return ir::make_literal(value);
}

inline ir::Node leaf(ir::NodeKind kind, std::string id, std::string ui_id) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = span(10, 5, 1, 1);
    return node;
}

// `{item} @ {count}`: the item text depends on both the loop item and component state, so a
// content-only change (same keys, different state) is observable without a structural change.
inline ir::ExprPtr item_text() {
    std::vector<ir::TemplatePart> parts;
    parts.push_back(ir::expr_part(ir::make_ref("item")));
    parts.push_back(ir::text_part(" @ "));
    parts.push_back(ir::expr_part(ir::make_ref("state::count")));
    return ir::make_template(std::move(parts));
}

// The same text over a counted prop, for the derived-source component where `count` is a prop.
inline ir::ExprPtr item_text_prop() {
    std::vector<ir::TemplatePart> parts;
    parts.push_back(ir::expr_part(ir::make_ref("item")));
    parts.push_back(ir::text_part(" @ "));
    parts.push_back(ir::expr_part(ir::make_ref("prop::count")));
    return ir::make_template(std::move(parts));
}

inline ir::IrModule make_dynamic_module() {
    ir::IrModule module;
    module.name = "dynamic";

    ir::Component component;
    component.id = "comp::Dynamic";
    component.component_id = "1";
    component.name = "Dynamic";
    component.source = span(0, 200, 1, 1);
    // A list-typed prop seeds the list state (the only IR-expressible list initial value).
    component.props.push_back({"seed", "list<string>", nullptr});
    component.state.push_back({"state::count", "count", "int", integer(0)});
    component.state.push_back(
        {"state::items", "items", "list<string>", ir::make_ref("prop::seed")});

    ir::Node root = leaf(ir::NodeKind::View, "node::1", "1");
    root.children.push_back(leaf(ir::NodeKind::Text, "node::2", "2"));
    root.children.back().text = ir::make_literal(std::string("Header"));

    // `{count > 0 && <Text>Positive</Text>}`: one conditional branch.
    ir::Node positive = leaf(ir::NodeKind::Text, "node::3", "3");
    positive.condition = ir::make_binary(">", ir::make_ref("state::count"), integer(0));
    positive.text = ir::make_literal(std::string("Positive"));
    root.children.push_back(std::move(positive));

    // Component-level interpolation next to the dynamic children.
    ir::Node counter = leaf(ir::NodeKind::Text, "node::4", "4");
    {
        std::vector<ir::TemplatePart> parts;
        parts.push_back(ir::text_part("Count: "));
        parts.push_back(ir::expr_part(ir::make_ref("state::count")));
        counter.text = ir::make_template(std::move(parts));
    }
    root.children.push_back(std::move(counter));

    // `{items.map((item) => <Text key={item} className={count > 1 ? "row on" : "row"}>{item} @
    // {count}</Text>)}`: the list template. The dynamic `className` reads component state, so a
    // selection class re-applies to the realized row when it changes (issue #1240). It keys off
    // `count > 1` rather than `count > 0` so the positive branch (also `count > 0`) stays present
    // while the class toggles, which keeps the row indices stable in the runtime test.
    ir::Node item = leaf(ir::NodeKind::Text, "node::5", "5");
    item.text = item_text();
    item.props.emplace(
        "className",
        ir::make_conditional(ir::make_binary(">", ir::make_ref("state::count"), integer(1)),
                             ir::make_literal(std::string("row on")),
                             ir::make_literal(std::string("row"))));
    item.key = ir::make_ref("item");
    item.loop = ir::Loop{"item", "", ir::make_ref("state::items")};
    root.children.push_back(std::move(item));

    // `count === 0 ? <View><Text>Empty</Text></View> : <View><Text>Filled</Text></View>`: two
    // complementary sibling branches, each with a child subtree.
    ir::Node empty = leaf(ir::NodeKind::View, "node::6", "6");
    empty.condition = ir::make_binary("==", ir::make_ref("state::count"), integer(0));
    ir::Node empty_text = leaf(ir::NodeKind::Text, "node::7", "7");
    empty_text.text = ir::make_literal(std::string("Empty"));
    empty.children.push_back(std::move(empty_text));
    root.children.push_back(std::move(empty));

    ir::Node filled = leaf(ir::NodeKind::View, "node::8", "8");
    filled.condition =
        ir::make_unary("!", ir::make_binary("==", ir::make_ref("state::count"), integer(0)));
    ir::Node filled_text = leaf(ir::NodeKind::Text, "node::9", "9");
    filled_text.text = ir::make_literal(std::string("Filled"));
    filled.children.push_back(std::move(filled_text));
    root.children.push_back(std::move(filled));

    // A native event binding next to the dynamic children (a developer-owned handler).
    ir::Node button = leaf(ir::NodeKind::Button, "node::10", "10");
    button.events.emplace("onClick", "bind::on_click");
    ir::Node add_text = leaf(ir::NodeKind::Text, "node::11", "11");
    add_text.text = ir::make_literal(std::string("Add"));
    button.children.push_back(std::move(add_text));
    root.children.push_back(std::move(button));

    ir::Node footer = leaf(ir::NodeKind::Text, "node::12", "12");
    footer.text = ir::make_literal(std::string("Footer"));
    root.children.push_back(std::move(footer));

    component.root = std::move(root);
    module.components.push_back(std::move(component));

    ir::Binding binding;
    binding.id = "bind::on_click";
    binding.component = "comp::Dynamic";
    binding.kind = ir::BindingKind::Event;
    binding.region = "on_click";
    binding.source = span(40, 10, 4, 3);
    binding.params.push_back({"event", "ClickEvent"});
    module.bindings.push_back(std::move(binding));
    return module;
}

// Issue #830: a `.map` loop whose source is a derived list, not a ref. The IR mirrors what lowering
// produces for
//
//   const visible = useMemo(() => rows.filter((row) => row.startsWith(query)), [rows, query]);
//   {visible.map((row) => <span key={row}>{row}</span>)}
//
// `rows` is a list prop, `query` a string prop, and the source is `listFilter(prop::rows, row =>
// startsWith(row, prop::query))`. The predicate's item name is `row`, which the loop does not use.
inline ir::IrModule make_filtered_module() {
    ir::IrModule module;
    module.name = "dynamic";

    ir::Component component;
    component.id = "comp::Filtered";
    component.component_id = "2";
    component.name = "Filtered";
    component.source = span(0, 160, 1, 1);
    component.props.push_back({"rows", "list<string>", nullptr});
    component.props.push_back({"query", "string", ir::make_literal(std::string(""))});
    component.props.push_back({"count", "int", ir::make_literal(std::int64_t{0})});
    // `noise` is read by nothing: it exercises "an unrelated cell changes, the cache does not
    // recompute and the list diff does not run" (issue #830).
    component.props.push_back({"noise", "int", ir::make_literal(std::int64_t{0})});

    ir::Node root = leaf(ir::NodeKind::View, "node::1", "1");

    // `{visible.map((row) => <Text key={row}>{row} @ {count}</Text>)}`: a derived list source. The
    // item text reads `count` so a content-only change is observable without a structural one.
    std::vector<ir::ExprPtr> predicate_args;
    predicate_args.push_back(ir::make_ref("row"));
    predicate_args.push_back(ir::make_ref("prop::query"));
    ir::ExprPtr predicate = ir::make_call("startsWith", std::move(predicate_args));
    ir::Node item = leaf(ir::NodeKind::Text, "node::2", "2");
    item.text = item_text_prop();
    item.key = ir::make_ref("item");
    item.loop = ir::Loop{
        "item", "", ir::make_list_filter(ir::make_ref("prop::rows"), "row", std::move(predicate))};
    root.children.push_back(std::move(item));

    component.root = std::move(root);
    module.components.push_back(std::move(component));
    return module;
}

} // namespace tessera::test::codegen_dynamic

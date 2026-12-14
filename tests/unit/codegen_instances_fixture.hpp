// SPDX-License-Identifier: MIT

// Hand-built IR for the per-branch and per-item instance fixtures (issue #231,
// docs/design/compiler-node-state.md). Shared by the codegen emission test (which owns the stored
// goldens through `--write`) and the runtime test that compiles those goldens.
//
// `Row` owns state and interpolates it, and maps a list-typed prop:
//   <View className="row">
//     <Text>{label}:{count}</Text>
//     {notes.map((note) => <Text key={note}>{note}</Text>)}
//   </View>
// `Page` exercises all four lifted forms:
//   <View>
//     {nums.map((n, i) => <View key={i}>{i > 0 && <Text>{n}</Text>}</View>)}      // presence per
//     item {entries.map((entry) => <Row key={entry} label={entry} notes={[entry]} />)} // keyed
//     instances {show && <Row label="cond" notes={[]} />}                                   //
//     conditional instance
//   </View>

#pragma once

#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/module.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace instances_fixture {

namespace ir = tessera::compiler::ir;

inline ir::SourceSpan span(std::uint32_t offset, std::uint32_t length) {
    ir::SourceSpan value;
    value.file = "ui/Instances.tsx";
    value.offset = offset;
    value.length = length;
    value.line = 1;
    value.column = offset + 1;
    value.end_line = 1;
    value.end_column = offset + length + 1;
    return value;
}

inline ir::ExprPtr text(std::string value) {
    return ir::make_literal(std::move(value));
}

inline ir::ExprPtr number(std::int64_t value) {
    return ir::make_literal(value);
}

inline ir::ExprPtr ref(std::string id) {
    return ir::make_ref(std::move(id));
}

inline ir::ExprPtr array_of(ir::ExprPtr element) {
    std::vector<ir::ExprPtr> elements;
    elements.push_back(std::move(element));
    return ir::make_array(std::move(elements));
}

inline ir::ExprPtr string_array(std::initializer_list<const char*> values) {
    std::vector<ir::ExprPtr> elements;
    for (const char* value : values) {
        elements.push_back(text(value));
    }
    return ir::make_array(std::move(elements));
}

inline ir::ExprPtr int_array(std::initializer_list<std::int64_t> values) {
    std::vector<ir::ExprPtr> elements;
    for (const std::int64_t value : values) {
        elements.push_back(number(value));
    }
    return ir::make_array(std::move(elements));
}

inline ir::Node node_of(ir::NodeKind kind, std::string id, std::string ui_id,
                        std::uint32_t offset) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = span(offset, 8);
    return node;
}

inline ir::Node text_node(std::string id, std::string ui_id, std::uint32_t offset,
                          ir::ExprPtr value) {
    ir::Node node = node_of(ir::NodeKind::Text, std::move(id), std::move(ui_id), offset);
    node.text = std::move(value);
    return node;
}

inline ir::Component make_row_component() {
    ir::Component row;
    row.id = "comp::Row";
    row.component_id = "9001";
    row.name = "Row";
    row.source = span(0, 120);
    row.props.push_back({"label", "string", nullptr, false});
    row.props.push_back({"notes", "list<string>", nullptr, false});
    row.state.push_back({"state::count", "count", "int", number(0)});

    row.root = node_of(ir::NodeKind::View, "node::1", "1101", 10);
    row.root.props.emplace("className", text("row"));
    // `{label}:{count}` as one template so the state cell is visible in the painted text.
    std::vector<ir::TemplatePart> parts;
    parts.push_back(ir::expr_part(ref("prop::label")));
    parts.push_back(ir::text_part(":"));
    parts.push_back(ir::expr_part(ref("state::count")));
    row.root.children.push_back(
        text_node("node::2", "1102", 20, ir::make_template(std::move(parts))));

    // The list-typed prop iterated inside the callee: `notes.map((note) => <Text>{note}</Text>)`.
    ir::Node notes = node_of(ir::NodeKind::View, "node::3", "1103", 30);
    notes.loop = ir::Loop{"note", std::string(), ref("prop::notes")};
    notes.key = ref("note");
    notes.children.push_back(text_node("node::4", "1104", 40, ref("note")));
    row.root.children.push_back(std::move(notes));
    return row;
}

inline ir::Component make_page_component() {
    ir::Component page;
    page.id = "comp::Page";
    page.component_id = "9002";
    page.name = "Page";
    page.source = span(200, 160);
    page.state.push_back({"state::show", "show", "bool", ir::make_literal(false)});
    page.state.push_back(
        {"state::entries", "entries", "list<string>", string_array({"a", "b", "c"})});
    page.state.push_back({"state::nums", "nums", "list<int>", int_array({10, 20})});

    page.root = node_of(ir::NodeKind::View, "node::1", "2101", 210);

    // A presence slot per item: `{nums.map((n, i) => <View key={i}>{i > 0 &&
    // <Text>{n}</Text>}</View>)}`.
    ir::Node per_item = node_of(ir::NodeKind::View, "node::2", "2102", 220);
    per_item.loop = ir::Loop{"n", "i", ref("state::nums")};
    per_item.key = ref("i");
    ir::Node presence = text_node("node::3", "2103", 230, ref("n"));
    presence.condition = ir::make_binary(">", ref("i"), number(0));
    per_item.children.push_back(std::move(presence));
    page.root.children.push_back(std::move(per_item));

    // A keyed list of component instances: the template root is the `Row` instance itself.
    ir::Node rows = node_of(ir::NodeKind::Component, "node::4", "2104", 240);
    rows.component = "comp::Row";
    rows.automation_id = "2104"; // the automation identity is `(template uiId, item key)`
    rows.loop = ir::Loop{"entry", std::string(), ref("state::entries")};
    rows.key = ref("entry");
    rows.props.emplace("label", ref("entry"));
    rows.props.emplace("notes", array_of(ref("entry")));
    page.root.children.push_back(std::move(rows));

    // A conditional instance: `{show && <Row label="cond" notes={[]} />}`.
    ir::Node conditional = node_of(ir::NodeKind::Component, "node::5", "2105", 250);
    conditional.component = "comp::Row";
    conditional.condition = ref("state::show");
    conditional.props.emplace("label", text("cond"));
    std::vector<ir::ExprPtr> none;
    conditional.props.emplace("notes", ir::make_array(std::move(none)));
    page.root.children.push_back(std::move(conditional));
    return page;
}

// `Frame` declares the slot and places it after its own text; every sibling of its Slot is static,
// which a conditional slot child requires (#1171).
inline ir::Component make_frame_component() {
    ir::Component frame;
    frame.id = "comp::Frame";
    frame.component_id = "9003";
    frame.name = "Frame";
    frame.source = span(300, 60);
    frame.source.file = "ui/Slots.tsx"; // sorts after ui/Instances.tsx (ir-v1 section 2)
    frame.props.push_back({"children", "children", nullptr, false});
    frame.root = node_of(ir::NodeKind::View, "node::1", "1301", 310);
    frame.root.children.push_back(text_node("node::2", "1302", 320, text("frame")));
    frame.root.children.push_back(node_of(ir::NodeKind::Slot, "node::3", "1303", 330));
    return frame;
}

// `Gate` puts dynamic slot content in two places:
//   <Frame>{open && <Text>shown</Text>}<Text>tail</Text></Frame>            // static instance
//   {names.map((name) => <Frame key={name}><Text>{name}</Text>{open && <Text>open</Text>}</Frame>)}
inline ir::Component make_gate_component() {
    ir::Component gate;
    gate.id = "comp::Gate";
    gate.component_id = "9004";
    gate.name = "Gate";
    gate.source = span(400, 160);
    gate.source.file = "ui/Slots.tsx";
    gate.state.push_back({"state::open", "open", "bool", ir::make_literal(false)});
    gate.state.push_back({"state::names", "names", "list<string>", string_array({"a", "b"})});
    gate.root = node_of(ir::NodeKind::View, "node::1", "1401", 410);

    ir::Node fixed = node_of(ir::NodeKind::Component, "node::2", "1402", 420);
    fixed.component = "comp::Frame";
    ir::Node shown = text_node("node::3", "1403", 430, text("shown"));
    shown.condition = ref("state::open");
    fixed.children.push_back(std::move(shown));
    fixed.children.push_back(text_node("node::4", "1404", 440, text("tail")));
    gate.root.children.push_back(std::move(fixed));

    ir::Node per_item = node_of(ir::NodeKind::Component, "node::5", "1405", 450);
    per_item.component = "comp::Frame";
    per_item.automation_id = "1405";
    per_item.loop = ir::Loop{"name", std::string(), ref("state::names")};
    per_item.key = ref("name");
    per_item.children.push_back(text_node("node::6", "1406", 460, ref("name")));
    ir::Node open_text = text_node("node::7", "1407", 470, text("open"));
    open_text.condition = ref("state::open");
    per_item.children.push_back(std::move(open_text));
    gate.root.children.push_back(std::move(per_item));
    return gate;
}

// `Panel` places its Slot between dynamic siblings (#1180): a conditional before it, a conditional
// and a list after it, so the Slot's index and its live node count both move at run time.
inline ir::Component make_panel_component() {
    ir::Component panel;
    panel.id = "comp::Panel";
    panel.component_id = "9005";
    panel.name = "Panel";
    panel.source = span(500, 120);
    panel.source.file = "ui/Slots.tsx";
    panel.props.push_back({"children", "children", nullptr, false});
    panel.state.push_back({"state::lit", "lit", "bool", ir::make_literal(false)});
    panel.state.push_back({"state::tags", "tags", "list<string>", string_array({"x", "y"})});
    panel.root = node_of(ir::NodeKind::View, "node::1", "1501", 510);
    ir::Node pre = text_node("node::2", "1502", 520, text("pre"));
    pre.condition = ref("state::lit");
    panel.root.children.push_back(std::move(pre));
    panel.root.children.push_back(node_of(ir::NodeKind::Slot, "node::3", "1503", 530));
    ir::Node post = text_node("node::4", "1504", 540, text("post"));
    post.condition = ref("state::lit");
    panel.root.children.push_back(std::move(post));
    ir::Node tag = text_node("node::5", "1505", 550, ref("tag"));
    tag.loop = ir::Loop{"tag", std::string(), ref("state::tags")};
    tag.key = ref("tag");
    panel.root.children.push_back(std::move(tag));
    return panel;
}

// `Deck` puts a conditional, a list and a static node directly in one `Panel`'s slot (#1179):
//   <Panel>{open && <Text>shown</Text>}{names.map((name) => <Text key={name}>{name}</Text>)}
//          <Text>tail</Text></Panel>
inline ir::Component make_deck_component() {
    ir::Component deck;
    deck.id = "comp::Deck";
    deck.component_id = "9006";
    deck.name = "Deck";
    deck.source = span(600, 160);
    deck.source.file = "ui/Slots.tsx";
    deck.state.push_back({"state::open", "open", "bool", ir::make_literal(false)});
    deck.state.push_back({"state::names", "names", "list<string>", string_array({"a"})});
    deck.root = node_of(ir::NodeKind::View, "node::1", "1601", 610);
    ir::Node panel = node_of(ir::NodeKind::Component, "node::2", "1602", 620);
    panel.component = "comp::Panel";
    ir::Node shown = text_node("node::3", "1603", 630, text("shown"));
    shown.condition = ref("state::open");
    panel.children.push_back(std::move(shown));
    ir::Node name = text_node("node::4", "1604", 640, ref("name"));
    name.loop = ir::Loop{"name", std::string(), ref("state::names")};
    name.key = ref("name");
    panel.children.push_back(std::move(name));
    panel.children.push_back(text_node("node::5", "1605", 650, text("tail")));
    deck.root.children.push_back(std::move(panel));
    return deck;
}

// `Nest` puts a list directly in the slot of a per-item `Frame` instance (#1191):
//   {names.map((name) => <Frame key={name}>{name}{tags.map((tag) => <Text
//   key={tag}>{name}:{tag}</Text>)}</Frame>)}
// The second slot child is static (the outer item's name), so the slot walk's positions and the
// retained reconcile's deterministic position are both exercised, and the inner text reads both
// loop levels.
inline ir::Component make_nest_component() {
    ir::Component nest;
    nest.id = "comp::Nest";
    nest.component_id = "9007";
    nest.name = "Nest";
    nest.source = span(700, 180);
    nest.source.file = "ui/Slots.tsx";
    nest.state.push_back({"state::names", "names", "list<string>", string_array({"a", "b"})});
    nest.state.push_back({"state::tags", "tags", "list<string>", string_array({"x", "y"})});
    nest.root = node_of(ir::NodeKind::View, "node::1", "1701", 710);

    ir::Node per_item = node_of(ir::NodeKind::Component, "node::2", "1702", 720);
    per_item.component = "comp::Frame";
    per_item.automation_id = "1702";
    per_item.loop = ir::Loop{"name", std::string(), ref("state::names")};
    per_item.key = ref("name");
    per_item.children.push_back(text_node("node::3", "1703", 730, ref("name")));
    ir::Node inner = text_node("node::4", "1704", 740, ref("name"));
    inner.loop = ir::Loop{"tag", std::string(), ref("state::tags")};
    inner.key = ref("tag");
    // The row text reads both levels: `{name}:{tag}`.
    std::vector<ir::TemplatePart> parts;
    parts.push_back(ir::expr_part(ref("name")));
    parts.push_back(ir::text_part(":"));
    parts.push_back(ir::expr_part(ref("tag")));
    inner.text = ir::make_template(std::move(parts));
    per_item.children.push_back(std::move(inner));
    nest.root.children.push_back(std::move(per_item));
    return nest;
}

// `Shell` puts a conditional component instance directly in `Frame`'s slot (issue #1162):
//   <Frame>{open && <Row label="in" notes={[]} />}<Text>tail</Text></Frame>
// The branch is the instance itself: codegen stores its host node in the caller's branch slot
// and the slot walk attaches it inside the callee's Slot parent at the Slot index.
inline ir::Component make_shell_component() {
    ir::Component shell;
    shell.id = "comp::Shell";
    shell.component_id = "9008";
    shell.name = "Shell";
    shell.source = span(800, 140);
    shell.source.file = "ui/Slots.tsx";
    shell.state.push_back({"state::open", "open", "bool", ir::make_literal(false)});
    shell.root = node_of(ir::NodeKind::View, "node::1", "1801", 810);

    ir::Node frame = node_of(ir::NodeKind::Component, "node::2", "1802", 820);
    frame.component = "comp::Frame";
    ir::Node row = node_of(ir::NodeKind::Component, "node::3", "1803", 830);
    row.component = "comp::Row";
    row.condition = ref("state::open");
    row.props.emplace("label", text("in"));
    std::vector<ir::ExprPtr> none;
    row.props.emplace("notes", ir::make_array(std::move(none)));
    frame.children.push_back(std::move(row));
    frame.children.push_back(text_node("node::4", "1804", 840, text("tail")));
    shell.root.children.push_back(std::move(frame));
    return shell;
}

inline ir::IrModule make_instances_module() {
    ir::IrModule module;
    module.name = "demo";
    // ir-v1 section 2 orders components by source file then name: Page before Row.
    ir::Component page = make_page_component();
    module.components.push_back(std::move(page));
    ir::Component row = make_row_component();
    module.components.push_back(std::move(row));
    // Appended, so the Page/Row component indices the other tests use stay put.
    // ir-v1 section 2 orders components by source file, then name.
    module.components.push_back(make_deck_component());
    module.components.push_back(make_frame_component());
    module.components.push_back(make_gate_component());
    // `Nest` sorts before `Panel` in the same file (ir-v1 section 2), so it goes first; both are
    // appended so the Page/Row indices the other tests use stay put.
    module.components.push_back(make_nest_component());
    module.components.push_back(make_panel_component());
    module.components.push_back(make_shell_component());
    return module;
}

} // namespace instances_fixture

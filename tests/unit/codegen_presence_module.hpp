// SPDX-License-Identifier: MIT

// Hand-built IR fixture for ADR-139 presence codegen and runtime tests: a keep conditional, a pop
// conditional, a wait-mode pair, an initial-true conditional and a presence-controlled keyed list.

#pragma once

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace tessera::test::codegen_presence {

namespace ir = tessera::compiler::ir;

inline ir::SourceSpan span(std::uint32_t offset, std::uint32_t length) {
    return ir::SourceSpan{"ui/Presence.tsx", offset, length, 1, 1, 1, 1 + length};
}

inline ir::Node leaf(ir::NodeKind kind, std::string id, std::string ui_id) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = span(1, 4);
    return node;
}

inline ir::Node text_node(std::string id, std::string ui_id, std::string text) {
    ir::Node node = leaf(ir::NodeKind::Text, std::move(id), std::move(ui_id));
    node.text = ir::make_literal(std::move(text));
    return node;
}

inline ir::IrModule make_presence_module() {
    ir::IrModule module;
    module.name = "presence";

    ir::Component component;
    component.id = "comp::Presence";
    component.component_id = "1";
    component.name = "Presence";
    component.source = span(0, 400);
    component.props.push_back({"seed", "list<string>", nullptr});
    component.state.push_back({"state::open", "open", "bool", ir::make_literal(false)});
    component.state.push_back({"state::intro", "intro", "bool", ir::make_literal(true)});
    component.state.push_back(
        {"state::items", "items", "list<string>", ir::make_ref("prop::seed")});

    ir::Node root = leaf(ir::NodeKind::View, "node::1", "1");
    root.children.push_back(text_node("node::2", "2", "Header"));

    // layout="keep" conditional.
    {
        ir::Node node = text_node("node::3", "3", "Keep");
        node.condition = ir::make_ref("state::open");
        node.presence = ir::Presence{ir::PresenceLayout::Keep, false, false};
        root.children.push_back(std::move(node));
    }
    root.children.push_back(text_node("node::4", "4", "Sep"));

    // layout="pop" conditional.
    {
        ir::Node node = text_node("node::5", "5", "Pop");
        node.condition = ir::make_ref("state::open");
        node.presence = ir::Presence{ir::PresenceLayout::Pop, false, false};
        root.children.push_back(std::move(node));
    }
    root.children.push_back(text_node("node::6", "6", "Sep2"));

    // mode="wait" alternative pair.
    {
        ir::Node a = text_node("node::7", "7", "WaitA");
        a.condition = ir::make_ref("state::open");
        a.presence = ir::Presence{ir::PresenceLayout::Keep, false, true};
        root.children.push_back(std::move(a));
        ir::Node b = text_node("node::8", "8", "WaitB");
        b.condition = ir::make_unary("!", ir::make_ref("state::open"));
        b.presence = ir::Presence{ir::PresenceLayout::Keep, false, true};
        root.children.push_back(std::move(b));
    }

    // Presence-controlled keyed list: each row is a View with one item Text child.
    {
        ir::Node row = leaf(ir::NodeKind::View, "node::9", "9");
        row.key = ir::make_ref("item");
        row.loop = ir::Loop{"item", "", ir::make_ref("state::items")};
        row.presence = ir::Presence{ir::PresenceLayout::Keep, false, false};
        ir::Node label = leaf(ir::NodeKind::Text, "node::10", "10");
        label.text = ir::make_ref("item");
        row.children.push_back(std::move(label));
        // Per-item conditional presence: exercises tick_item_presence_<parent> emission.
        ir::Node extra = text_node("node::11", "11", "Extra");
        extra.condition = ir::make_ref("state::open");
        extra.presence = ir::Presence{ir::PresenceLayout::Keep, false, false};
        row.children.push_back(std::move(extra));
        root.children.push_back(std::move(row));
    }

    // initial={true}: present at mount and runs :entering.
    {
        ir::Node node = text_node("node::12", "12", "Intro");
        node.condition = ir::make_ref("state::intro");
        node.presence = ir::Presence{ir::PresenceLayout::Keep, true, false};
        root.children.push_back(std::move(node));
    }
    root.children.push_back(text_node("node::13", "13", "Footer"));

    component.root = std::move(root);
    module.components.push_back(std::move(component));
    return module;
}

} // namespace tessera::test::codegen_presence

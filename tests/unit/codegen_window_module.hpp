// SPDX-License-Identifier: MIT
//
// IR fixture for the windowed-list tests (ADR-087 amendment 1): one component, a header, a keyed
// list the compiler marked `windowing = "auto"` over 200 rows, and a footer, so the position
// accounting around the list is exercised from both sides.
//
//   node::2 text   "Header"
//   node::3 view   one row, key `item`, windowed list over state::items
//   node::4 text   `{item}`
//   node::5 text   "Footer"

#pragma once

#include "tessera/compiler/codegen/codegen.hpp"
#include "tessera/compiler/ir/validate.hpp"

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace tessera::test::codegen_window {

namespace ir = tessera::compiler::ir;

inline ir::Node leaf(ir::NodeKind kind, std::string id, std::string ui_id) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = ir::SourceSpan{"ui/Feed.tsx", 10, 5, 1, 1, 1, 6};
    return node;
}

inline ir::ExprPtr rows(int count) {
    std::vector<ir::ExprPtr> values;
    for (int i = 0; i < count; ++i) {
        values.push_back(ir::make_literal("row-" + std::to_string(i)));
    }
    return ir::make_array(std::move(values));
}

// `windowing` is the loop's value: "auto", "on", or empty for a plain list.
inline ir::IrModule make_window_module(const std::string& windowing = "auto") {
    ir::IrModule module;
    module.name = "winfeed";

    ir::Component component;
    component.id = "comp::Feed";
    component.component_id = "1";
    component.name = "Feed";
    component.source = ir::SourceSpan{"ui/Feed.tsx", 0, 100, 1, 1, 1, 101};
    component.state.push_back({"state::items", "items", "list<string>", rows(200)});

    ir::Node root = leaf(ir::NodeKind::View, "node::1", "1");
    ir::Node header = leaf(ir::NodeKind::Text, "node::2", "2");
    header.text = ir::make_literal(std::string("Header"));
    root.children.push_back(std::move(header));

    ir::Node row = leaf(ir::NodeKind::View, "node::3", "3");
    row.key = ir::make_ref("item");
    row.loop = ir::Loop{"item", "", ir::make_ref("state::items"), windowing};
    ir::Node text = leaf(ir::NodeKind::Text, "node::4", "4");
    std::vector<ir::TemplatePart> parts;
    parts.push_back(ir::expr_part(ir::make_ref("item")));
    text.text = ir::make_template(std::move(parts));
    row.children.push_back(std::move(text));
    root.children.push_back(std::move(row));

    ir::Node footer = leaf(ir::NodeKind::Text, "node::5", "5");
    footer.text = ir::make_literal(std::string("Footer"));
    root.children.push_back(std::move(footer));

    component.root = std::move(root);
    module.components.push_back(std::move(component));
    return module;
}

} // namespace tessera::test::codegen_window

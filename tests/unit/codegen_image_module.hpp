// SPDX-License-Identifier: MIT
//
// `Image` payload IR fixture for the codegen tests: one component with an `Image` that writes a
// literal `src` and a non-empty `alt`, one decorative image (`alt=""`), one with
// `decodeSize="original"`, and one with an explicit `aria-label` that must win the name precedence.

#pragma once

#include "tessera/compiler/codegen/codegen.hpp"

#include <cstdint>
#include <string>
#include <utility>

namespace tessera::test::codegen_image {

namespace ir = tessera::compiler::ir;

inline ir::SourceSpan span(std::uint32_t offset, std::uint32_t length, std::uint32_t line,
                           std::uint32_t column) {
    return ir::SourceSpan{"ui/Gallery.tsx", offset, length, line, column, line, column + length};
}

inline ir::Node leaf(ir::NodeKind kind, std::string id, std::string ui_id) {
    ir::Node node;
    node.kind = kind;
    node.id = std::move(id);
    node.ui_id = std::move(ui_id);
    node.source = span(10, 5, 1, 1);
    return node;
}

inline ir::ExprPtr text(std::string value) {
    return ir::make_literal(std::move(value));
}

// `src` and a non-empty `alt`: an image payload and an `aria-label` name.
inline ir::Node named_image() {
    ir::Node node = leaf(ir::NodeKind::Image, "node::2", "2");
    node.props["src"] = text("assets/hero.png");
    node.props["alt"] = text("Hero");
    return node;
}

// `alt=""`: decorative, so a `role="presentation"` and no name.
inline ir::Node decorative_image() {
    ir::Node node = leaf(ir::NodeKind::Image, "node::3", "3");
    node.props["src"] = text("assets/spacer.png");
    node.props["alt"] = text("");
    return node;
}

// `decodeSize="original"`: the payload sets `decode_original`.
inline ir::Node original_image() {
    ir::Node node = leaf(ir::NodeKind::Image, "node::4", "4");
    node.props["src"] = text("assets/photo.jpg");
    node.props["alt"] = text("Photo");
    node.props["decodeSize"] = text("original");
    return node;
}

// An explicit `aria-label` wins over `alt`, so `alt` must not be mapped a second time.
inline ir::Node aria_labeled_image() {
    ir::Node node = leaf(ir::NodeKind::Image, "node::5", "5");
    node.props["src"] = text("assets/icon.png");
    node.props["alt"] = text("Icon");
    node.props["aria-label"] = text("Settings");
    return node;
}

inline ir::IrModule make_image_module() {
    ir::IrModule module;
    module.name = "gallery";

    ir::Component component;
    component.id = "comp::Gallery";
    component.component_id = "1";
    component.name = "Gallery";
    component.source = span(0, 200, 1, 1);

    ir::Node root = leaf(ir::NodeKind::View, "node::1", "1");
    root.children.push_back(named_image());
    root.children.push_back(decorative_image());
    root.children.push_back(original_image());
    root.children.push_back(aria_labeled_image());
    component.root = std::move(root);

    module.components.push_back(std::move(component));
    return module;
}

// One `Image` carrying `srcSet` (and an `alt`), the responsive form (#1299). An optional `sizes`
// adds the layout width a `w` descriptor is measured against.
inline ir::Node srcset_image(std::string src_set, std::string sizes = {}) {
    ir::Node node = leaf(ir::NodeKind::Image, "node::2", "2");
    node.props["srcSet"] = text(std::move(src_set));
    node.props["alt"] = text("Responsive");
    if (!sizes.empty()) {
        node.props["sizes"] = text(std::move(sizes));
    }
    return node;
}

// A structured `sources` list (ADR-092, #1299): one media `<source>` group over an `<img>`
// fallback, which is the `<picture>` shape the flat `srcSet` form cannot express.
inline ir::IrModule make_sources_module() {
    ir::IrModule module;
    module.name = "gallery";

    ir::Component component;
    component.id = "comp::Gallery";
    component.component_id = "1";
    component.name = "Gallery";
    component.source = span(0, 200, 1, 1);

    ir::Node root = leaf(ir::NodeKind::View, "node::1", "1");
    ir::Node node = leaf(ir::NodeKind::Image, "node::2", "2");
    node.props["alt"] = text("Hero");
    ir::ImageSourceGroup wide;
    wide.media = "(min-width: 800px)";
    wide.sizes = "50vw";
    wide.candidates.push_back(ir::ImageSourceFile{"assets/wide.png", 1.0f, 0});
    wide.candidates.push_back(ir::ImageSourceFile{"assets/wide-2x.png", 2.0f, 0});
    node.image_sources.push_back(std::move(wide));
    ir::ImageSourceGroup fallback;
    fallback.candidates.push_back(ir::ImageSourceFile{"assets/hero.png", 0.0f, 0});
    node.image_sources.push_back(std::move(fallback));
    root.children.push_back(std::move(node));
    component.root = std::move(root);

    module.components.push_back(std::move(component));
    return module;
}

inline ir::IrModule make_srcset_module(std::string src_set, std::string sizes = {}) {
    ir::IrModule module;
    module.name = "gallery";

    ir::Component component;
    component.id = "comp::Gallery";
    component.component_id = "1";
    component.name = "Gallery";
    component.source = span(0, 200, 1, 1);

    ir::Node root = leaf(ir::NodeKind::View, "node::1", "1");
    root.children.push_back(srcset_image(std::move(src_set), std::move(sizes)));
    component.root = std::move(root);

    module.components.push_back(std::move(component));
    return module;
}

// One `Image` binding `onLoad` (a typed `ImageLoadEvent` handler) and one binding `onError`
// (parameterless): the load-outcome events (#1358, ADR-098). The module carries the two handlers so
// codegen wires a tracker per node and dispatch_image_loads() calls each handler.
inline ir::IrModule make_image_load_module() {
    ir::IrModule module;
    module.name = "gallery";

    ir::Component component;
    component.id = "comp::Gallery";
    component.component_id = "1";
    component.name = "Gallery";
    component.source = span(0, 200, 1, 1);

    ir::Handler on_load;
    on_load.id = "handler::1";
    on_load.params.push_back(ir::Param{"e", "ImageLoadEvent"});
    on_load.source = span(20, 5, 2, 3);
    on_load.actions.push_back(ir::Action{});
    on_load.actions.back().kind = ir::ActionKind::Set;
    on_load.actions.back().target = "state::loaded";
    on_load.actions.back().value = ir::make_ref("e.index");
    component.handlers.push_back(std::move(on_load));

    ir::Handler on_error;
    on_error.id = "handler::2";
    on_error.source = span(40, 5, 3, 3);
    on_error.actions.push_back(ir::Action{});
    on_error.actions.back().kind = ir::ActionKind::Set;
    on_error.actions.back().target = "state::failed";
    on_error.actions.back().value = ir::make_literal(true);
    component.handlers.push_back(std::move(on_error));

    component.state.push_back(
        {"state::loaded", "loaded", "int", ir::make_literal(std::int64_t{0})});
    component.state.push_back({"state::failed", "failed", "bool", ir::make_literal(false)});

    ir::Node root = leaf(ir::NodeKind::View, "node::1", "1");
    ir::Node loaded = leaf(ir::NodeKind::Image, "node::2", "2");
    loaded.props["src"] = text("assets/hero.png");
    loaded.props["alt"] = text("Hero");
    loaded.events.emplace("onLoad", "handler::1");
    root.children.push_back(std::move(loaded));
    ir::Node failed = leaf(ir::NodeKind::Image, "node::3", "3");
    failed.props["src"] = text("assets/missing.png");
    failed.props["alt"] = text("Missing");
    failed.events.emplace("onError", "handler::2");
    root.children.push_back(std::move(failed));
    component.root = std::move(root);

    module.components.push_back(std::move(component));
    return module;
}

} // namespace tessera::test::codegen_image

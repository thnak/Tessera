// SPDX-License-Identifier: MIT
//
// AppHost::verify_incremental(): the safety net for the incremental style and layout paths. Every
// cache that is keyed on something other than the content it serves can go stale; this recomputes
// the answer from scratch and compares, so the failure is a test failure with a node id in it
// instead of a wrong pixel. The layout half lives with `fill_layout_input` (host_layout_gate.cpp).

#include "host_impl.hpp"
#include "tessera/ui/paint/scene_style_sync.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene_style/scene_style_provider.hpp"
#include "tessera/ui/scene_style/settle_style.hpp"

#include <string>
#include <vector>

namespace tessera::app {

namespace {

// Pre-order, the order a style pass walks.
const ui::Node* first_style_difference(const ui::Node& node, ui::paint::StyleProvider& have,
                                       ui::paint::StyleProvider& want) {
    if (!have.resolve(node).equals(want.resolve(node))) {
        return &node;
    }
    for (const auto& child : node.live_children()) {
        if (const ui::Node* found = first_style_difference(*child, have, want)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

bool AppHost::Impl::verify_style(std::string& why) {
    if (tree == nullptr || provider == nullptr || sheet.has_container_queries()) {
        return true;
    }
    ui::style::SceneStyleTree fresh_tree(root);
    fresh_tree.set_viewport(config.width, config.height);
    ui::layout::install_container_source(settle, fresh_tree);
    ui::paint::SceneStyleProvider fresh_provider(sheet, fresh_tree);
    // Only a restyle pass resolves through the tree, which is where container sizes come from.
    fresh_provider.begin_restyle(false);
    const ui::Node* differs = first_style_difference(root, *provider, fresh_provider);
    fresh_provider.end_restyle();
    if (differs != nullptr) {
        why = "style: node id " + std::to_string(differs->id()) +
              " has a different computed style than one computed from scratch";
        return false;
    }
    return true;
}

bool AppHost::Impl::verify_scene(std::string& why) {
    if (tree == nullptr || provider == nullptr || sheet.has_container_queries()) {
        return true;
    }
    // What the scene sync applied (z-index, transform, outsets, glass, filter) is correct when a
    // whole sync from a fresh tree has nothing left to change. A bug shows as a changed count; the
    // sync then repairs the node, which is fine because the caller is failing anyway.
    ui::style::SceneStyleTree fresh_tree(root);
    fresh_tree.set_viewport(config.width, config.height);
    ui::layout::install_container_source(settle, fresh_tree);
    ui::paint::SceneStyleProvider fresh_provider(sheet, fresh_tree);
    fresh_provider.begin_restyle(false);
    const ui::paint::SceneStyleSyncResult result =
        ui::paint::sync_scene_style(root, fresh_provider);
    fresh_provider.end_restyle();
    const std::size_t moved = result.changed_z_index + result.changed_transform +
                              result.changed_outsets + result.changed_glass + result.changed_filter;
    if (moved != 0) {
        why = "scene sync: a whole sync from scratch still changed " + std::to_string(moved) +
              " node value(s) (z-index " + std::to_string(result.changed_z_index) + ", transform " +
              std::to_string(result.changed_transform) + ", outsets " +
              std::to_string(result.changed_outsets) + ")";
        return false;
    }
    return true;
}

std::optional<std::string> AppHost::verify_incremental() {
    impl_->ensure_cascade();
    std::string why;
    if (!impl_->verify_style(why) || !impl_->verify_layout(why) || !impl_->verify_scene(why)) {
        return why;
    }
    return std::nullopt;
}

} // namespace tessera::app

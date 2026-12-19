// SPDX-License-Identifier: MIT

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene_style/scroll_style_sync.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"
#include "tessera/ui/style_apply/scroll_style_apply.hpp"

namespace tessera::ui::style {

namespace {

void sync_node(Node& node, SceneStyleTree& tree, const CompiledStyleSheet& sheet,
               ScrollStyleSyncResult& result) {
    const ComputedStyle computed = tree.compute(sheet, node);
    ++result.nodes;
    if (style_apply::apply_scroll_style(node, computed)) {
        ++result.changed;
    }
    for (const auto& child : node.live_children()) {
        sync_node(*child, tree, sheet, result);
    }
}

} // namespace

ScrollStyleSyncResult sync_scroll_style(Node& root, SceneStyleTree& tree,
                                        const CompiledStyleSheet& sheet) {
    ScrollStyleSyncResult result;
    sync_node(root, tree, sheet, result);
    return result;
}

} // namespace tessera::ui::style

// SPDX-License-Identifier: MIT
//
// AppHost::verify_incremental(): the safety net for the incremental style and layout paths. Every
// cache that is keyed on something other than the content it serves can go stale; this recomputes
// the answer from scratch and compares, so the failure is a test failure with a node id in it
// instead of a wrong pixel. The layout half lives with `fill_layout_input` (host_layout_gate.cpp).

#include "host_impl.hpp"
#include "tessera/ui/scene/node.hpp"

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
    for (const auto& child : node.children()) {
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
    ui::paint::SceneStyleProvider fresh_provider(sheet, fresh_tree);
    if (const ui::Node* differs = first_style_difference(root, *provider, fresh_provider)) {
        why = "style: node id " + std::to_string(differs->id()) +
              " has a different computed style than one computed from scratch";
        return false;
    }
    return true;
}

std::optional<std::string> AppHost::verify_incremental() {
    std::string why;
    if (!impl_->verify_style(why) || !impl_->verify_layout(why)) {
        return why;
    }
    return std::nullopt;
}

} // namespace tessera::app

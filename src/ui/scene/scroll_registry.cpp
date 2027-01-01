// SPDX-License-Identifier: MIT
//
// The thread's scroll containers (include/tessera/ui/scene/scroll_registry.hpp).

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/scene/scroll_registry.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"
#include "tessera/ui/scene/sticky.hpp"

#include <algorithm>

namespace tessera::ui::scroll_registry {
namespace {

thread_local std::vector<Node*> g_nodes;

// A node that can neither move nor fade anything: it may leave until a setter registers it again.
bool inert(const Node& node) {
    return !node.scrollable_x() && !node.scrollable_y() && !node.scroll_animation_active() &&
           node.scrollbar_alpha() <= 0.0f && !node.scrollbar_held() &&
           node.scroll_motion().at_rest();
}

bool within(const Node& root, const Node* node) {
    for (; node != nullptr; node = node->parent()) {
        if (node == &root) {
            return true;
        }
    }
    return false;
}

} // namespace

void note(Node& node) {
    if (std::find(g_nodes.begin(), g_nodes.end(), &node) == g_nodes.end()) {
        g_nodes.push_back(&node);
    }
}

void forget(const Node* node) noexcept {
    scroll_snap::forget(node); // a snap area need not be a scroll container
    sticky::forget(node);
    if (g_nodes.empty()) {
        return;
    }
    const auto found = std::find(g_nodes.begin(), g_nodes.end(), node);
    if (found != g_nodes.end()) {
        g_nodes.erase(found);
    }
}

void collect_under(const Node& root, std::vector<Node*>& out) {
    out.clear();
    std::erase_if(g_nodes, [](const Node* node) { return inert(*node); });
    for (Node* node : g_nodes) {
        if (within(root, node)) {
            out.push_back(node);
        }
    }
}

std::size_t size() noexcept {
    return g_nodes.size();
}

} // namespace tessera::ui::scroll_registry

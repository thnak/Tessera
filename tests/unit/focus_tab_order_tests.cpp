// SPDX-License-Identifier: MIT
//
// Where Tab goes, as in a browser: from a node outside the sequential order (`tabIndex={-1}`) to
// its neighbour in tree order.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node.hpp"

#include <memory>
#include <string_view>

namespace {

using tessera::ui::FocusManager;
using tessera::ui::Node;
using tessera::ui::NodeId;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "focus_tab_order: " << message << "\n";
        ++failures;
    }
}

Node& add(Node& parent, NodeId id, int tab_index = 0, bool focusable = true) {
    auto node = std::make_unique<Node>(id);
    node->set_focusable(focusable);
    node->set_tab_index(tab_index);
    return parent.add_child(std::move(node));
}

// before, panel(-1) [inside_a, inside_b], after
void from_a_node_outside_the_order() {
    Node root(1);
    Node& before = add(root, 2);
    Node& panel = add(root, 3, -1);
    Node& inside_a = add(panel, 4);
    Node& inside_b = add(panel, 5);
    Node& skipped = add(root, 6, -1);
    Node& after = add(root, 7);
    FocusManager manager;
    manager.set_root(root);

    (void)manager.request_focus(&panel);
    check(manager.focus_next(root) && manager.focused() == &inside_a,
          "Tab from a tabIndex -1 panel enters the panel");
    (void)manager.request_focus(&panel);
    check(manager.focus_previous(root) && manager.focused() == &before,
          "Shift+Tab from a tabIndex -1 panel goes to the node before it");
    (void)manager.request_focus(&skipped);
    check(manager.focus_next(root) && manager.focused() == &after,
          "Tab from a tabIndex -1 node goes to the next one");
    (void)manager.request_focus(&skipped);
    check(manager.focus_previous(root) && manager.focused() == &inside_b,
          "Shift+Tab from a tabIndex -1 node goes to the previous one");
}

void wraps_past_the_ends() {
    Node root(1);
    Node& first_skipped = add(root, 2, -1);
    Node& middle = add(root, 3);
    Node& positive = add(root, 4, 1);
    Node& last_skipped = add(root, 5, -1);
    FocusManager manager;
    manager.set_root(root);

    (void)manager.request_focus(&last_skipped);
    check(manager.focus_next(root) && manager.focused() == &positive,
          "Tab past the last node wraps to the start of the order");
    (void)manager.request_focus(&first_skipped);
    check(manager.focus_previous(root) && manager.focused() == &middle,
          "Shift+Tab before the first node wraps to the end of the order");
}

} // namespace

int main() {
    from_a_node_outside_the_order();
    wraps_past_the_ends();
    if (failures == 0) {
        tessera::testing::out() << "focus_tab_order: ok\n";
    }
    return failures == 0 ? 0 : 1;
}

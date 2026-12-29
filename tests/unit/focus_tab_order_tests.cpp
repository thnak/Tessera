// SPDX-License-Identifier: MIT
//
// Where Tab goes, as in a browser: from a node outside the sequential order (`tabIndex={-1}`) to
// its neighbour in tree order, and into a roving-focus group onto the selected item.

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

void into_a_group_on_the_selected_item(bool radio) {
    Node root(1);
    Node& before = add(root, 2);
    Node& group = add(root, 3, 0, false);
    group.set_focus_group(Node::FocusGroup::Horizontal);
    Node& one = add(group, 4);
    Node& two = add(group, 5);
    Node& three = add(group, 6);
    Node& after = add(root, 7);
    const std::string_view state = radio ? "aria-checked" : "aria-selected";
    for (Node* item : {&one, &two, &three}) {
        item->set_role(radio ? "radio" : "tab");
        (void)item->set_aria(state, item == &two ? "true" : "false");
    }
    FocusManager manager;
    manager.set_root(root);

    (void)manager.request_focus(&before);
    check(manager.focus_next(root) && manager.focused() == &two,
          "Tab into a group lands on the selected item");
    check(manager.focus_next(root) && manager.focused() == &after, "the group is one Tab stop");
    check(manager.focus_previous(root) && manager.focused() == &two,
          "Shift+Tab into a group lands on the selected item");

    // Focus moved inside the group without selecting: that item is the stop until focus leaves.
    (void)manager.request_focus(&three);
    check(manager.focus_next(root) && manager.focused() == &after,
          "Tab leaves the group from an unselected item");
    check(manager.focus_previous(root) && manager.focused() == &two,
          "coming back lands on the selected item, not the last focused one");

    // Selection changed while focus was elsewhere.
    (void)two.set_aria(state, "false");
    (void)one.set_aria(state, "true");
    (void)manager.request_focus(&before);
    check(manager.focus_next(root) && manager.focused() == &one, "the new selection is the stop");
}

} // namespace

int main() {
    from_a_node_outside_the_order();
    wraps_past_the_ends();
    into_a_group_on_the_selected_item(false);
    into_a_group_on_the_selected_item(true);
    if (failures == 0) {
        tessera::testing::out() << "focus_tab_order: ok\n";
    }
    return failures == 0 ? 0 : 1;
}

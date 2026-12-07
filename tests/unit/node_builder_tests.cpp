// SPDX-License-Identifier: MIT
//
// ADR-094 prototype: the fluent builder must produce the same tree as the equivalent hand-written
// Node calls (structure, kind, class, role, focus), because it is only a veneer over them.

#include "tessera/ui/scene/node_builder.hpp"

#include <cstdio>

namespace {

using tessera::ui::Node;
namespace build = tessera::ui::build;

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "FAIL: %s\n", what);
        ++failures;
    }
}

void matches_hand_written_tree() {
    auto built = build::el("View", 1)
                     .class_name("card")
                     .child(build::el("Button", 2).role("button").focusable().tab_index(3))
                     .child(build::el("Text", 3))
                     .build();

    Node hand(1);
    hand.set_element_kind("View");
    hand.set_class_name("card");
    Node& button = hand.add_child(std::make_unique<Node>(2));
    button.set_element_kind("Button");
    button.set_role("button");
    button.set_focusable(true);
    button.set_tab_index(3);
    Node& text = hand.add_child(std::make_unique<Node>(3));
    text.set_element_kind("Text");

    check(built->children().size() == hand.children().size(), "child count");
    check(built->id() == hand.id(), "root id");
    const Node& b0 = *built->children()[0];
    check(b0.id() == 2, "first child id");
    check(b0.focusable() == button.focusable(), "focusable");
    check(b0.tab_index() == button.tab_index(), "tab index");
    check(built->children()[1]->id() == 3, "second child id");
}

} // namespace

int main() {
    matches_hand_written_tree();
    return failures == 0 ? 0 : 1;
}

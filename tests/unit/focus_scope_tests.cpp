// SPDX-License-Identifier: MIT

// Focus scope (trap and restore) and roving focus (issue #236), headless through the InputRouter:
// the nodes are built the way generated code builds a `focusTrap` / `focusGroup` View.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

#include <memory>
#include <string_view>

namespace {

using tessera::ui::FocusManager;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::InputRouter;
using tessera::ui::Node;
namespace key = tessera::ui::key;

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "focus_scope: " << message << "\n";
        ++failures;
    }
}

Node& add(Node& parent, tessera::ui::NodeId id, bool focusable = true) {
    Node& node = parent.add_child(std::make_unique<Node>(id));
    node.set_focusable(focusable);
    node.set_tab_index(0);
    return node;
}

void press(InputRouter& router, Node& root, tessera::ui::KeyCode code, bool shift = false) {
    InputEvent event;
    event.type = InputEventType::KeyDown;
    event.key = code;
    if (shift) {
        event.modifiers = tessera::ui::Modifier::Shift;
    }
    router.dispatch(root, event);
}

// A trap confines Tab to its subtree, and hiding it restores the focus held before it opened.
void test_trap_confines_tab_and_restores_focus() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& opener = add(root, 2);
    Node& other = add(root, 3);
    Node& dialog = add(root, 4, false);
    dialog.set_focus_trap(true);
    Node& ok = add(dialog, 5);
    Node& cancel = add(dialog, 6);
    dialog.set_visible(false);
    InputRouter router;
    FocusManager& focus = router.focus_manager();
    focus.set_root(root);
    focus.request_focus(&opener);
    focus.sync_focus_trap(root);
    check(focus.focused() == &opener, "a hidden scope changes nothing");

    dialog.set_visible(true);
    focus.sync_focus_trap(root);
    check(focus.focused() == &ok, "showing the scope moves focus into it");
    press(router, root, key::kTab);
    check(focus.focused() == &cancel, "Tab moves inside the scope");
    press(router, root, key::kTab);
    check(focus.focused() == &ok, "Tab wraps inside the scope, never to the page");
    check(!focus.allows_focus(other), "the page behind the scope is not focusable");

    dialog.set_visible(false);
    focus.sync_focus_trap(root);
    check(focus.focused() == &opener, "hiding the scope restores the previous focus");
    press(router, root, key::kTab);
    check(focus.focused() == &other, "Tab reaches the page again");
}

// The focused node of a scope can go away (the "Next" button of a viewer on its last page): focus
// returns to the scope, so its keys keep working.
void test_trap_recovers_a_removed_focus() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& dialog = add(root, 2, false);
    dialog.set_focus_trap(true);
    Node& close = add(dialog, 3);
    Node& next = add(dialog, 4);
    FocusManager focus;
    focus.set_root(root);
    focus.sync_focus_trap(root);
    focus.request_focus(&next);
    (void)dialog.remove_child(next);
    focus.sync_focus_trap(root);
    check(focus.focused() == &close, "the scope takes the focus of a removed node");
    focus.clear_focus();
    focus.sync_focus_trap(root);
    check(focus.focused() == nullptr, "a cleared focus stays cleared");
}

// A press on the label of a control focuses the control, as in a browser.
void test_press_focuses_the_nearest_focusable() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& button = add(root, 2);
    button.set_bounds({10, 10, 80, 30});
    Node& text = add(button, 3, false);
    text.set_bounds({0, 0, 80, 30});
    InputRouter router;
    InputEvent event;
    event.type = InputEventType::PointerDown;
    event.x = 20;
    event.y = 20;
    const auto pressed = router.dispatch(root, event);
    check(pressed.target == &text, "the press hits the text");
    check(router.focus_manager().focused() == &button, "the button around it takes focus");
    event.x = 180;
    event.y = 180;
    router.dispatch(root, event);
    check(router.focus_manager().focused() == nullptr, "a press outside clears it");
}

// A nested scope wins over its ancestor and releases back to it.
void test_nested_scopes() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& outer = add(root, 2, false);
    outer.set_focus_trap(true);
    Node& outer_item = add(outer, 3);
    Node& inner = add(outer, 4, false);
    inner.set_focus_trap(true);
    Node& inner_item = add(inner, 5);
    inner.set_visible(false);
    FocusManager focus;
    focus.set_root(root);
    focus.sync_focus_trap(root);
    check(focus.focused() == &outer_item, "the outer scope takes focus");
    inner.set_visible(true);
    focus.sync_focus_trap(root);
    check(focus.focused() == &inner_item, "the nested scope takes focus");
    inner.set_visible(false);
    focus.sync_focus_trap(root);
    check(focus.focused() == &outer_item, "closing the nested scope returns to the outer one");
}

// A group is one Tab stop; arrows of its axis move among the items and wrap; Home and End jump.
void test_roving_focus() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& before = add(root, 2);
    Node& group = add(root, 3, false);
    group.set_focus_group(Node::FocusGroup::Horizontal);
    Node& a = add(group, 4);
    Node& b = add(group, 5);
    Node& c = add(group, 6);
    Node& after = add(root, 7);
    InputRouter router;
    FocusManager& focus = router.focus_manager();
    focus.set_root(root);

    press(router, root, key::kTab);
    check(focus.focused() == &before, "Tab reaches the control before the group");
    press(router, root, key::kTab);
    check(focus.focused() == &a, "Tab enters the group at its first item");
    press(router, root, key::kTab);
    check(focus.focused() == &after, "the group is one Tab stop");

    focus.request_focus(&a);
    press(router, root, key::kArrowRight);
    check(focus.focused() == &b, "ArrowRight moves to the next item");
    press(router, root, key::kArrowDown);
    check(focus.focused() == &b, "an arrow of the other axis does nothing");
    press(router, root, key::kEnd);
    check(focus.focused() == &c, "End moves to the last item");
    press(router, root, key::kArrowRight);
    check(focus.focused() == &a, "ArrowRight wraps to the first item");
    press(router, root, key::kArrowLeft);
    check(focus.focused() == &c, "ArrowLeft wraps to the last item");
    press(router, root, key::kHome);
    check(focus.focused() == &a, "Home moves to the first item");

    focus.request_focus(&c);
    focus.request_focus(&after);
    press(router, root, key::kTab, true);
    check(focus.focused() == &c, "Shift+Tab re-enters at the item that was last active");
}

// In a right-to-left group Left is forward and Right is back; Home and End keep their ends.
void test_roving_focus_right_to_left() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& group = add(root, 2, false);
    group.set_focus_group(Node::FocusGroup::Horizontal);
    tessera::ui::ScrollbarLook look;
    look.rtl = true; // what the style sync records for `direction: rtl`
    group.set_scrollbar_look(look);
    Node& a = add(group, 3);
    Node& b = add(group, 4);
    add(group, 5);
    InputRouter router;
    FocusManager& focus = router.focus_manager();
    focus.set_root(root);
    focus.request_focus(&a);
    press(router, root, key::kArrowLeft);
    check(focus.focused() == &b, "rtl: ArrowLeft moves to the next item");
    press(router, root, key::kArrowRight);
    check(focus.focused() == &a, "rtl: ArrowRight moves back");
    press(router, root, key::kHome);
    check(focus.focused() == &a, "rtl: Home is still the first item");
}

void test_vertical_and_both_axes() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& column = add(root, 2, false);
    column.set_focus_group(Node::FocusGroup::Vertical);
    Node& first = add(column, 3);
    Node& second = add(column, 4);
    InputRouter router;
    router.focus_manager().set_root(root);
    router.focus_manager().request_focus(&first);
    press(router, root, key::kArrowRight);
    check(router.focus_manager().focused() == &first, "a vertical group ignores ArrowRight");
    press(router, root, key::kArrowDown);
    check(router.focus_manager().focused() == &second, "a vertical group takes ArrowDown");
    column.set_focus_group(Node::FocusGroup::Both);
    press(router, root, key::kArrowLeft);
    check(router.focus_manager().focused() == &first, "a both-axes group takes ArrowLeft");
}

// Items carry their label as `aria-label`, borrowed from static storage like generated code.
Node& add_item(Node& parent, tessera::ui::NodeId id, std::string_view label) {
    Node& node = add(parent, id);
    node.set_aria("aria-label", label);
    return node;
}

void type(InputRouter& router, Node& root, char c, double time_s) {
    InputEvent event;
    event.type = InputEventType::Text;
    event.text_codepoint = static_cast<std::uint32_t>(c);
    event.timestamp_s = time_s;
    router.dispatch(root, event);
}

void test_typeahead() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& list = add(root, 2, false);
    list.set_focus_group(Node::FocusGroup::Vertical);
    list.set_typeahead(true);
    Node& apple = add_item(list, 3, "Apple");
    Node& banana = add_item(list, 4, "Banana");
    Node& blueberry = add_item(list, 5, "Blueberry");
    Node& cherry = add_item(list, 6, "Cherry");
    InputRouter router;
    FocusManager& focus = router.focus_manager();
    focus.set_root(root);
    focus.request_focus(&apple);

    type(router, root, 'c', 10.0);
    check(focus.focused() == &cherry, "a character jumps to the item that starts with it");
    type(router, root, 'b', 20.0);
    check(focus.focused() == &banana, "the first match after the focused item wins (wraps)");
    type(router, root, 'b', 20.2);
    check(focus.focused() == &blueberry, "a repeated character cycles through its items");
    type(router, root, 'b', 20.4);
    check(focus.focused() == &banana, "and wraps around");
    type(router, root, 'l', 30.0);
    check(focus.focused() == &banana, "no item starts with `l`: focus stays");
    type(router, root, 'b', 40.0);
    type(router, root, 'l', 40.3);
    check(focus.focused() == &blueberry, "a growing prefix narrows the match");
    type(router, root, 'A', 60.0);
    check(focus.focused() == &apple, "matching ignores case, and the prefix reset after a second");

    list.set_typeahead(false);
    type(router, root, 'c', 70.0);
    check(focus.focused() == &apple, "typeahead is off without the flag");
}

} // namespace

void count_click(void* context, const tessera::ui::Event&) {
    ++*static_cast<int*>(context);
}

// Issue #1035: a radiogroup is a "both" roving group; arrows land on and select the next enabled
// radio (wrapping, skipping aria-disabled), Home/End only move, and the group is one Tab stop that
// skips a disabled first radio.
void test_radio_roving() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& group = add(root, 2, false);
    group.set_role("radiogroup");
    group.set_focus_group(Node::FocusGroup::Both);
    Node& off = add(group, 3);
    Node& a = add(group, 4);
    Node& b = add(group, 5);
    Node& gone = add(group, 6);
    Node& c = add(group, 7);
    int selected[5] = {};
    Node* radios[5] = {&off, &a, &b, &gone, &c};
    for (int i = 0; i < 5; ++i) {
        radios[i]->set_role("radio");
        radios[i]->bind_event(tessera::ui::EventType::Click, &count_click, &selected[i]);
    }
    off.set_aria("aria-disabled", "true");
    gone.set_aria("aria-disabled", "true");
    InputRouter router;
    FocusManager& focus = router.focus_manager();
    focus.set_root(root);

    press(router, root, key::kTab);
    check(focus.focused() == &a, "Tab enters the group at the first enabled radio");
    press(router, root, key::kArrowDown);
    check(focus.focused() == &b && selected[2] == 1, "ArrowDown moves to and selects the next");
    press(router, root, key::kArrowRight);
    check(focus.focused() == &c && selected[4] == 1, "the disabled radio is skipped");
    press(router, root, key::kArrowDown);
    check(focus.focused() == &a && selected[1] == 1, "the arrow wraps past the disabled first");
    press(router, root, key::kArrowUp);
    check(focus.focused() == &c && selected[4] == 2, "ArrowUp wraps to the last enabled radio");
    press(router, root, key::kHome);
    check(focus.focused() == &a && selected[1] == 1, "Home moves without selecting");
    check(selected[0] == 0 && selected[3] == 0, "a disabled radio is never selected");
}

// The live-trap count that lets a trap-free scene skip the per-frame tree walk: it follows the flag
// (including a no-op set) and a node destroyed while it still carries the flag.
void test_trap_count_tracks_flag_and_destruction() {
    const std::uint32_t base = tessera::ui::scene_focus_trap_count();
    {
        Node root(1);
        Node& a = add(root, 2);
        Node& b = add(root, 3);
        a.set_focus_trap(true);
        a.set_focus_trap(true);
        check(tessera::ui::scene_focus_trap_count() == base + 1, "setting twice counts once");
        b.set_focus_trap(true);
        check(tessera::ui::scene_focus_trap_count() == base + 2, "a second node counts");
        a.set_focus_trap(false);
        a.set_focus_trap(false);
        check(tessera::ui::scene_focus_trap_count() == base + 1, "clearing twice uncounts once");
    }
    check(tessera::ui::scene_focus_trap_count() == base, "destroying a trapped node uncounts it");
}

// ADR-109: a "grid" group roves in two dimensions over cells grouped by their "row" ancestor: the
// column is kept between rows, nothing wraps, Ctrl+Home/End are the grid corners, and a focused
// textbox keeps its arrow keys.
void test_grid_roving() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& grid = add(root, 2, false);
    grid.set_focus_group(Node::FocusGroup::Grid);
    Node* cells[3][3] = {};
    for (int r = 0; r < 3; ++r) {
        Node& row = add(grid, static_cast<tessera::ui::NodeId>(10 + r), false);
        row.set_role("row");
        for (int c = 0; c < 3; ++c) {
            cells[r][c] = &add(row, static_cast<tessera::ui::NodeId>(100 + r * 10 + c));
        }
    }
    InputRouter router;
    FocusManager& focus = router.focus_manager();
    focus.set_root(root);
    press(router, root, key::kTab);
    check(focus.focused() == cells[0][0], "Tab enters the grid at the first cell");
    press(router, root, key::kArrowRight);
    check(focus.focused() == cells[0][1], "Right moves within the row");
    press(router, root, key::kArrowDown);
    check(focus.focused() == cells[1][1], "Down keeps the column");
    press(router, root, key::kArrowDown);
    press(router, root, key::kArrowDown);
    check(focus.focused() == cells[2][1], "Down stops at the last row (no wrap)");
    press(router, root, key::kEnd);
    check(focus.focused() == cells[2][2], "End is the row end");
    press(router, root, key::kArrowRight);
    check(focus.focused() == cells[2][2], "Right stops at the row end (no wrap to the next row)");
    press(router, root, key::kHome);
    check(focus.focused() == cells[2][0], "Home is the row start");
    press(router, root, key::kArrowLeft);
    check(focus.focused() == cells[2][0], "Left stops at the row start");
    press(router, root, key::kPageUp);
    check(focus.focused() == cells[0][0], "Page Up clamps at the first row");
    check(focus.move_in_focus_group(root, key::kEnd, true) && focus.focused() == cells[2][2],
          "Ctrl+End is the last cell");
    check(focus.move_in_focus_group(root, key::kHome, true) && focus.focused() == cells[0][0],
          "Ctrl+Home is the first cell");
    cells[0][0]->set_role("textbox");
    press(router, root, key::kArrowRight);
    check(focus.focused() == cells[0][0], "a focused textbox keeps its arrow keys");
}

int main() {
    test_grid_roving();
    test_trap_count_tracks_flag_and_destruction();
    test_radio_roving();
    test_typeahead();
    test_trap_confines_tab_and_restores_focus();
    test_trap_recovers_a_removed_focus();
    test_press_focuses_the_nearest_focusable();
    test_nested_scopes();
    test_roving_focus();
    test_roving_focus_right_to_left();
    test_vertical_and_both_axes();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "focus scope tests passed\n";
    return 0;
}

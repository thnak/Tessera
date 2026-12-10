// SPDX-License-Identifier: MIT

// #1199 end to end: a parent maps a list of names and binds an `onClick` on the template's `View`
// to an inline handler that reads the loop item and index (`setLast(i + 1); setName(entry);
// onPicked(i + 1)`). The TSX is compiled through the real front end into generated C++, then a
// click on an item's node reaches the handler with *that* item's values, including after the list
// shifts under the same keys. This is the scene-event counterpart of #1196's callback prop.

#include "tessera/testing/err_stream.hpp"
#include "Host.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool has_text(const ui::Node& node, std::string_view text) {
    const std::optional<ui::PaintData>& paint = node.paint_data();
    if (paint && paint->text == text) {
        return true;
    }
    for (const auto& child : node.children()) {
        if (has_text(*child, text)) {
            return true;
        }
    }
    return false;
}

// The `radio` nodes (one per row), in tree order.
void collect_rows(ui::Node& node, std::vector<ui::Node*>& out) {
    if (node.role() == "radio") {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect_rows(*child, out);
    }
}

ui::Node* find_kind(ui::Node& node, std::string_view kind) {
    if (node.element_kind() == kind) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (ui::Node* found = find_kind(*child, kind)) {
            return found;
        }
    }
    return nullptr;
}

void click(ui::Node& node) {
    ui::Event event;
    event.type = ui::EventType::Click;
    event.x = 4.0f;
    event.y = 4.0f;
    event.pointer_kind = ui::PointerKind::Mouse;
    event.button = ui::PointerButton::Left;
    ui::dispatch_event_to(node, event);
}

} // namespace

int main() {
    ui::Node root(1);
    list_scene_event::Host host;
    std::vector<int> picked;
    host.prop_onPicked_ = [&picked](int n) { picked.push_back(n); };
    host.build(root);

    std::vector<ui::Node*> rows;
    collect_rows(root, rows);
    check(rows.size() == 3, "one row per list item");
    if (rows.size() != 3) {
        return 1;
    }
    check(has_text(root, "none"), "nothing is picked yet");

    click(*rows[1]);
    host.update();
    check(has_text(root, "b"), "the scene-event handler read the loop item of the clicked row");
    check(picked.size() == 1 && picked[0] == 2,
          "the scene-event handler read the loop index and passed i + 1 to the callback prop");

    click(*rows[2]);
    host.update();
    check(picked.size() == 2 && picked[1] == 3, "each row's adapter keeps its own index");

    // The list shifts under the same index keys: the first row now shows the next item, and its
    // adapter has to see that item, not the one it was built with.
    ui::Node* swap = find_kind(root, "Button");
    check(swap != nullptr, "the swap button exists");
    if (swap != nullptr) {
        click(*swap);
        host.update();
    }
    rows.clear();
    collect_rows(root, rows);
    check(rows.size() == 2, "the list now has two rows");
    if (rows.size() == 2) {
        // Row 1 held "b" before the shift and holds "c" now.
        click(*rows[1]);
        host.update();
        check(has_text(root, "c"), "a refreshed adapter reads the row's current item");
        check(picked.back() == 2, "and its current index");
    }
    if (failures == 0) {
        tessera::testing::out() << "codegen_list_scene_event: ok\n";
    }
    return failures == 0 ? 0 : 1;
}

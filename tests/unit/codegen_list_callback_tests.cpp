// SPDX-License-Identifier: MIT

// #1196 end to end: a parent renders one `Picker` instance per list item, and the `onPick` arrow
// reads the loop item and index (`setLast(i + 1); setName(entry); onPicked(i + 1)`). The TSX is
// compiled through the real front end into generated C++, then a click on an item's node reaches
// the handler with that item's values, including after the list changes under the same keys.

#include "Host.hpp"
#include "Picker.hpp"
#include "tessera/testing/err_stream.hpp"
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

// The `radio` nodes (one per picker), in tree order.
void collect_radios(ui::Node& node, std::vector<ui::Node*>& out) {
    if (node.role() == "radio") {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect_radios(*child, out);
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
    list_callback::Host host;
    std::vector<int> picked;
    host.prop_onPicked_ = [&picked](int n) { picked.push_back(n); };
    host.build(root);
    host.apply_props();

    std::vector<ui::Node*> radios;
    collect_radios(root, radios);
    check(radios.size() == 3, "one Picker per list item");
    if (radios.size() != 3) {
        return 1;
    }
    check(has_text(root, "none"), "nothing is picked yet");

    click(*radios[1]);
    host.update();
    check(has_text(root, "b"), "the handler read the loop item of the clicked row");
    check(picked.size() == 1 && picked[0] == 2,
          "the handler read the loop index and passed i + 1 to the callback prop");

    click(*radios[2]);
    host.update();
    check(picked.size() == 2 && picked[1] == 3, "each row's handler keeps its own index");

    // The list shifts under the same index keys: the first row now shows the next item, and its
    // handler has to see that item, not the one it was built with. "b" was already picked, so the
    // text check below uses the index to tell the two apart.
    ui::Node* swap = find_kind(root, "Button");
    check(swap != nullptr, "the swap button exists");
    if (swap != nullptr) {
        click(*swap);
        host.update();
    }
    radios.clear();
    collect_radios(root, radios);
    check(radios.size() == 2, "the list now has two rows");
    if (radios.size() == 2) {
        // Row 1 held "b" before the shift and holds "c" now.
        click(*radios[1]);
        host.update();
        check(has_text(root, "c"), "a rebound handler reads the row's current item");
        check(picked.back() == 2, "and its index");
    }
    if (failures == 0) {
        tessera::testing::out() << "codegen_list_callback: ok\n";
    }
    return failures == 0 ? 0 : 1;
}

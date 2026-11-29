// SPDX-License-Identifier: MIT

// End-to-end runtime proof of dynamic slot content (#1171, #1176) on the ADR-040 generated base: a
// conditional directly in the slot of a static instance is attached and detached in place inside
// the callee's Slot parent (no wrapper element), and a per-item instance receives its own slot
// content built from the loop variable. The generated sample is the committed
// `instances/{Frame,Gate}.g.hpp`. No GPU.

#include "Frame.hpp"
#include "Gate.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string painted_text(const ui::Node& node) {
    const auto& paint = node.paint_data();
    return paint.has_value() ? paint->text : std::string();
}

// The texts of a callee root's children, in order: `frame|shown|tail`.
std::string texts(const ui::Node& host) {
    std::string out;
    if (host.children().empty()) {
        return out;
    }
    for (const auto& child : host.children()[0]->children()) {
        out += (out.empty() ? "" : "|") + painted_text(*child);
    }
    return out;
}

void test_conditional_slot_child() {
    demo::Gate gate;
    ui::Node root(1000);
    gate.build(root);
    ui::Node& view = *root.children()[0];
    check(view.children().size() == 3, "one static instance and two per-item instances");
    if (view.children().size() != 3) {
        return;
    }
    ui::Node& fixed = *view.children()[0];
    check(texts(fixed) == "frame|tail", "a hidden conditional slot child is absent");

    gate.set_open(true);
    gate.update();
    check(texts(fixed) == "frame|shown|tail",
          "the conditional slot child attaches at its source position inside the callee");
    const ui::Node* shown = fixed.children()[0]->children()[1].get();
    check(shown->parent() == fixed.children()[0].get(),
          "the slot child sits directly under the callee's Slot parent (no wrapper)");

    gate.set_open(false);
    gate.update();
    check(texts(fixed) == "frame|tail", "hiding detaches it again");

    gate.set_open(true);
    gate.update();
    check(texts(fixed) == "frame|shown|tail", "showing again reattaches in place");
    check(fixed.children()[0]->children()[1].get() == shown, "the same node is reattached");
}

void test_per_item_slot_content() {
    demo::Gate gate;
    ui::Node root(2000);
    gate.build(root);
    ui::Node& view = *root.children()[0];
    check(view.children().size() == 3, "two per-item instances follow the static one");
    if (view.children().size() != 3) {
        return;
    }
    check(texts(*view.children()[1]) == "frame|a", "item a receives its own slot text");
    check(texts(*view.children()[2]) == "frame|b", "item b receives its own slot text");

    gate.set_open(true);
    gate.update();
    check(texts(*view.children()[1]) == "frame|a|open",
          "a per-item conditional slot child attaches after the item's static slot child");
    check(texts(*view.children()[2]) == "frame|b|open", "every item toggles");

    gate.set_names(std::vector<std::string>{"b"});
    gate.update();
    check(view.children().size() == 2, "a removed key drops its instance");
    check(texts(*view.children()[1]) == "frame|b|open", "the kept key keeps its slot content");
}

} // namespace

int main() {
    test_conditional_slot_child();
    test_per_item_slot_content();
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "codegen slot runtime tests passed\n";
    return 0;
}

// SPDX-License-Identifier: MIT

// End-to-end runtime proof of dynamic slot content (#1171, #1176) on the ADR-040 generated base: a
// conditional directly in the slot of a static instance is attached and detached in place inside
// the callee's Slot parent (no wrapper element), and a per-item instance receives its own slot
// content built from the loop variable. The generated sample is the committed
// `instances/{Frame,Gate}.g.hpp`. No GPU.

#include "Deck.hpp"
#include "Frame.hpp"
#include "Gate.hpp"
#include "Nest.hpp"
#include "Panel.hpp"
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

void test_list_and_dynamic_siblings() {
    demo::Deck deck;
    ui::Node root(3000);
    deck.build(root);
    deck.update();
    ui::Node& view = *root.children()[0];
    check(view.children().size() == 1, "the deck holds one Panel host");
    if (view.children().size() != 1) {
        return;
    }
    demo::Panel& panel = deck.child_2();
    const auto flush = [&] {
        panel.update();
        deck.update();
    };
    const auto now = [&] { return texts(*view.children()[0]); };
    check(now() == "a|tail|x|y", "a list in slot content attaches inside the callee: " + now());

    deck.set_open(true);
    flush();
    check(now() == "shown|a|tail|x|y", "a conditional before the list attaches in place: " + now());

    panel.set_lit(true);
    flush();
    check(now() == "pre|shown|a|tail|post|x|y",
          "callee siblings before and after the Slot follow its live count: " + now());

    deck.set_names(std::vector<std::string>{"b", "c"});
    flush();
    check(now() == "pre|shown|b|c|tail|post|x|y",
          "the slot list grows and shrinks inside the Slot: " + now());

    deck.set_open(false);
    flush();
    check(now() == "pre|b|c|tail|post|x|y", "hiding the slot conditional detaches it: " + now());

    panel.set_lit(false);
    deck.set_open(true);
    flush();
    check(now() == "shown|b|c|tail|x|y",
          "both sides toggling in one flush keeps the order: " + now());

    deck.set_names(std::vector<std::string>{});
    panel.set_lit(true);
    flush();
    check(now() == "pre|shown|tail|post|x|y",
          "an empty slot list keeps the rest in place: " + now());
}

// A list directly in the slot of a per-item instance (#1191): each outer item owns its inner
// rows inside the callee's Slot, after the item's static slot child. Reorder, filter and a
// changed inner source all reconcile per outer item; inner NodeIds never alias across items.
void test_per_item_slot_list() {
    demo::Nest nest;
    ui::Node root(4000);
    nest.build(root);
    nest.update();
    ui::Node& view = *root.children()[0];
    check(view.children().size() == 2, "two per-item Frame instances");
    if (view.children().size() != 2) {
        return;
    }
    const auto texts_of = [](const ui::Node& host) {
        std::string out;
        if (host.children().empty()) {
            return out;
        }
        for (const auto& child : host.children()[0]->children()) {
            out += (out.empty() ? "" : "|") + painted_text(*child);
        }
        return out;
    };
    check(texts_of(*view.children()[0]) == "frame|a|a:x|a:y",
          "item a carries its retained rows after its static slot child: " +
              texts_of(*view.children()[0]));
    check(texts_of(*view.children()[1]) == "frame|b|b:x|b:y",
          "item b carries its own retained rows: " + texts_of(*view.children()[1]));

    // Inner NodeIds are distinct across outer items (the two-level stride).
    const ui::Node* row_a = view.children()[0]->children()[0]->children()[2].get();
    const ui::Node* row_b = view.children()[1]->children()[0]->children()[2].get();
    check(row_a->id() != row_b->id(), "retained rows of different outer items have distinct ids");

    // The inner source changes: every outer item reconciles its own table.
    nest.set_tags(std::vector<std::string>{"z"});
    nest.update();
    check(texts_of(*view.children()[0]) == "frame|a|a:z",
          "item a's retained list follows the inner source: " + texts_of(*view.children()[0]));
    check(texts_of(*view.children()[1]) == "frame|b|b:z",
          "item b's retained list follows the inner source: " + texts_of(*view.children()[1]));
    check(view.children()[0]->children()[0]->children()[2].get() != row_a,
          "a changed inner key builds a fresh row");

    // Outer reorder: each item's retained rows travel with their key.
    nest.set_names(std::vector<std::string>{"b", "a"});
    nest.update();
    check(texts_of(*view.children()[0]) == "frame|b|b:z",
          "the reordered item keeps its retained rows: " + texts_of(*view.children()[0]));
    check(texts_of(*view.children()[1]) == "frame|a|a:z",
          "the other item is untouched: " + texts_of(*view.children()[1]));

    // Outer filter: a removed key drops its instance and its retained rows with it.
    nest.set_names(std::vector<std::string>{"b"});
    nest.update();
    check(view.children().size() == 1, "a removed outer key drops its instance");
    check(texts_of(*view.children()[0]) == "frame|b|b:z",
          "the kept key keeps its retained rows: " + texts_of(*view.children()[0]));
}

} // namespace

int main() {
    test_list_and_dynamic_siblings();
    test_conditional_slot_child();
    test_per_item_slot_content();
    test_per_item_slot_list();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen slot runtime tests passed\n";
    return 0;
}

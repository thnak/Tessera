// SPDX-License-Identifier: MIT
//
// Handler language gaps end to end (ADR-111): `Picker.g.hpp` is generated at build time from TSX
// with a `for...of` handler loop, array spread and `Set` state (codegen_handler_lang_emit). This
// test builds the component, clicks its views and checks the state each handler leaves, which
// proves the generated loop, concat and unique helpers are valid C++ with the evaluator's meaning.

#include "Picker.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

struct Rig {
    demo::Picker picker;
    tessera::ui::Node root{900};

    Rig() {
        picker.build(root);
    }

    // Clicks the `index`th child view of the component's root and runs the update after it.
    bool click(std::size_t index) {
        tessera::ui::Event event;
        event.type = tessera::ui::EventType::Click;
        if (root.children().empty() || root.children()[0]->children().size() <= index) {
            return false;
        }
        const bool handled = root.children()[0]->children()[index]->run_event_bindings(event) == 1;
        picker.update();
        return handled;
    }
};

using Strings = std::vector<std::string>;

void test_for_of_with_if() {
    Rig rig;
    check(rig.click(0), "the loop view has a click binding");
    check(rig.picker.count() == 2, "the loop ran its body for the two items that are not b");
}

void test_set_unique_and_has() {
    Rig rig;
    check(rig.click(1), "the set view has a click binding");
    check((rig.picker.chosen() == Strings{"b", "a"}), "new Set([...chosen, b, a, b]) is unique");
    check(rig.click(1), "click again");
    check((rig.picker.chosen() == Strings{"b", "a"}), "adding again leaves the same members");
    check(rig.click(4), "the clear view has a click binding");
    check(rig.picker.chosen().empty(), "new Set() empties the set");
}

void test_array_spread() {
    Rig rig;
    check(rig.click(2), "the spread view has a click binding");
    check((rig.picker.items() == Strings{"z", "a", "b", "c", "y"}),
          "[\"z\", ...items, \"y\"] concatenates in source order");
}

void test_set_state_built_at_run_time() {
    // Issue #1618: new Set(list) and new Set([...list, ...]) are evaluated when the state is built,
    // seeded from the list state the component holds (the Record/Map runtime-initial convention).
    Rig rig;
    check((rig.picker.seeded() == Strings{"a", "b", "c"}),
          "new Set(items) starts from the items state");
    check((rig.picker.more() == Strings{"a", "b", "c", "z"}),
          "new Set([...items, a, z]) spreads and keeps the first of each member");
}

void test_loop_over_a_spread_source() {
    // Issue #1533: a handler loop walks a `listConcat` (`[...items, "d"]`) of four elements.
    Rig rig;
    check(rig.click(5), "the spread loop view has a click binding");
    check(rig.picker.count() == 400, "the loop ran for each spread item and the appended one");
}

void test_loop_over_a_filtered_source() {
    Rig rig;
    rig.click(1); // chosen = {b, a}
    rig.click(3);
    check(rig.picker.count() == 20, "the loop walked filter(chosen.has): a and b, +10 each");
}

void test_accumulating_loop_runs_as_reduce() {
    // Issue #1533: `let sum = 0; for (const it of items) { if (...) sum += 1; }` is a
    // `reduce_list` local; the click stores the folded count (two items are not "b").
    Rig rig;
    check(rig.click(6), "the accumulating loop view has a click binding");
    check(rig.picker.count() == 2, "the fold counted the two items that are not b");
}

} // namespace

int main() {
    test_for_of_with_if();
    test_set_unique_and_has();
    test_array_spread();
    test_set_state_built_at_run_time();
    test_loop_over_a_spread_source();
    test_loop_over_a_filtered_source();
    test_accumulating_loop_runs_as_reduce();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen handler lang runtime tests passed\n";
    return 0;
}

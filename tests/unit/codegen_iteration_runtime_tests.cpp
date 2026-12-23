// SPDX-License-Identifier: MIT
//
// The handler and state forms of issue #1533 end to end: `Deck.g.hpp` is generated at build time
// (codegen_iteration_emit) from TSX with a handler `switch`, `forEach`, destructured loop items,
// map and set iteration and a looping block `useMemo`. The test clicks its views and checks the
// state each handler leaves.

#include "Deck.hpp"
#include "tessera/testing/err_stream.hpp"

#include <string_view>

namespace {

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

struct Rig {
    demo::Deck deck;
    tessera::ui::Node root{900};

    Rig() {
        deck.build(root);
    }

    // Clicks the `index`th child view of the component's root and runs the update after it.
    void click(std::size_t index) {
        tessera::ui::Event event;
        event.type = tessera::ui::EventType::Click;
        const bool present =
            !root.children().empty() && root.children()[0]->children().size() > index;
        check(present, "the view exists");
        if (present) {
            check(root.children()[0]->children()[index]->run_event_bindings(event) == 1,
                  "the view has one click binding");
            deck.update();
        }
    }

    [[nodiscard]] std::size_t views() const {
        return root.children()[0]->children().size();
    }
};

void test_switch() {
    Rig rig;
    rig.click(0);
    check(rig.deck.mode() == "b", "case \"a\" sets b");
    rig.click(0);
    check(rig.deck.mode() == "d", "the grouped cases set d");
    rig.click(0);
    check(rig.deck.mode() == "a", "default sets a");
}

void test_for_each_return_continues() {
    Rig rig;
    rig.click(1);
    // A handler reads the state it started with, as in React, so the last element wins.
    check(rig.deck.log() == "c", "`return` skips one element and the loop goes on");
}

void test_map_and_set_iteration() {
    Rig rig;
    rig.click(2);
    rig.click(3);
    check(rig.views() == 11, "the filtered entries mount one row");
    rig.click(4);
    check(rig.deck.n() == 5, "`m.forEach` walks the values and ends on the last");
    rig.click(5);
    check(rig.deck.n() == 2222, "Array.from, keys spread and set values count their entries");
    rig.click(6);
    check(rig.deck.log() == "j", "`for (const [k, v] of m)` walks the keys");
    check(rig.deck.n() == 2227, "`m.entries()` binds each value");
}

void test_destructured_items() {
    Rig rig;
    rig.click(7);
    check(rig.deck.log() == "s", "the destructured loop head reads each field");
    check(rig.deck.n() == 3, "the quantity of the last row");
    rig.click(8);
    check(rig.deck.log() == "ss", "`continue` in a case leaves the loop body");
}

void test_entries_filter_and_memo() {
    Rig rig;
    rig.click(9);
    check(rig.deck.n() == 60, "an empty map filters to nothing and the memo sums the rows");
    rig.click(2);
    rig.click(3);
    rig.click(9);
    check(rig.deck.n() == 61, "one entry passes the filter");
}

} // namespace

int main() {
    test_switch();
    test_for_each_return_continues();
    test_map_and_set_iteration();
    test_destructured_items();
    test_entries_filter_and_memo();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen iteration runtime tests passed\n";
    return 0;
}

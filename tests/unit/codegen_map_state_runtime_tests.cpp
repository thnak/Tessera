// SPDX-License-Identifier: MIT
//
// Record and Map state end to end (ADR-111 item 4): `Board.g.hpp` is generated at build time from
// TSX holding `Record<string, int>` and `Map<string, string>` state (codegen_map_state_emit). The
// test builds the component, clicks its views and checks the maps each handler leaves.

#include "Board.hpp"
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
    demo::Board board;
    tessera::ui::Node root{900};

    Rig() {
        board.build(root);
    }

    // Clicks the `index`th child view of the component's root and runs the update after it.
    bool click(std::size_t index) {
        tessera::ui::Event event;
        event.type = tessera::ui::EventType::Click;
        if (root.children().empty() || root.children()[0]->children().size() <= index) {
            return false;
        }
        const bool handled = root.children()[0]->children()[index]->run_event_bindings(event) == 1;
        board.update();
        return handled;
    }
};

void test_record_update_and_read() {
    Rig rig;
    check((rig.board.scores() == tessera::ui::StringMap<int>{{"a", 1}}),
          "the literal initial holds a");
    check(rig.click(0), "the set view has a click binding");
    check(rig.board.scores().get("x") == 5, "{ ...scores, [key]: 5 } writes the computed key");
    check(rig.board.scores().get("a") == 1, "the spread keeps the other entries");
    check(rig.click(1), "the increment view has a click binding");
    check(rig.board.scores().get("x") == 6, "scores[key] + 1 reads the entry");
    check((rig.board.scores().keys() == std::vector<std::string>{"a", "x"}),
          "order is insertion order");
    check(rig.board.scores().get("missing") == 0, "a missing key reads as the zero value");
    check(rig.click(6), "the keys view has a click binding");
    check(rig.board.key() == "many", "length(Object.keys(scores)) counts the entries");
    check(rig.click(3), "the clear view has a click binding");
    check(rig.board.scores().size() == 0, "setScores({}) empties the map");
}

void test_map_keys_loop() {
    // Issue #1533: `for (const k of Object.keys(scores))` walks the map's keys at run time.
    Rig rig;
    check(rig.click(7), "the map keys loop view has a click binding");
    check(rig.board.key() == "loop-hit", "the loop found the initial `a` entry");
}

void test_map_values_and_direct_loop() {
    // Issue #1533: `Object.values(scores)` and a direct `for (const k of scores)` loop (keys).
    Rig rig;
    check(rig.click(8), "the Object.values view has a click binding");
    check(rig.board.key() == "values-ok", "the values loop summed the initial entry");
    check(rig.click(9), "the direct map loop view has a click binding");
    check(rig.board.key() == "direct-ok", "the direct loop walked the map's keys");
}

void test_object_entries() {
    // Issue #1533: the destructured entry forms of `Object.entries`, and `.size` on a map.
    Rig rig;
    check(rig.click(10), "the entries loop view has a click binding");
    check(rig.board.key() == "a", "the loop read the key and its value");
    check(rig.click(11), "the accumulating entries view has a click binding");
    check(rig.board.key() == "sum-size-ok", "the value sum plus `.size` is 2");
    check(rig.click(12), "the entries map view has a click binding");
    check(rig.board.key() == "map-ok", "`.map` over entries bound value and index");
    check(rig.root.children()[0]->children().size() == 14, "one row per entry is mounted");
    check(rig.click(0), "adding an entry runs");
    check(rig.root.children()[0]->children().size() == 15, "the new entry mounts a row");
}

void test_map_set_has_get_delete() {
    Rig rig;
    check(!rig.board.names().has("k"), "new Map() starts empty");
    check(rig.click(2), "the set view has a click binding");
    check(rig.board.names().get("k") == "v", "new Map(names).set(k, v) adds the entry");
    check(rig.click(4), "the has view has a click binding");
    check(rig.board.key() == "v", "names.has(k) guards, names.get(k) reads");
    check(rig.click(5), "the delete view has a click binding");
    check(!rig.board.names().has("k"), "new Map(names).delete(k) removes the entry");
}

} // namespace

int main() {
    test_record_update_and_read();
    test_map_keys_loop();
    test_map_values_and_direct_loop();
    test_map_set_has_get_delete();
    test_object_entries();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen map state runtime tests passed\n";
    return 0;
}

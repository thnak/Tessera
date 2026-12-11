// SPDX-License-Identifier: MIT

// End-to-end runtime proof of list indexing (issue #1610, ADR-134) on the ADR-040 generated base,
// over the committed tests/golden/codegen/list_index bases (TSX in list_index_fixture.hpp): an
// index in range shows the element (or its member), one outside the list shows the zero value or
// the written fallback, a changed list is read afresh, a record list prop follows the caller's
// state and is not copied while unchanged, and an indexed slot's `panels.length` is the caller's
// entry count. No GPU.

#include "Board.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace ui = tessera::ui;
using list_index::gen::Row;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

// Every painted, non-empty text under `node`, pre-order: `n0|n1|a`.
void collect(const ui::Node& node, std::string& out) {
    const auto& paint = node.paint_data();
    if (paint.has_value() && !paint->text.empty()) {
        out += (out.empty() ? "" : "|") + paint->text;
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

std::string texts(const ui::Node& node) {
    std::string out;
    collect(node, out);
    return out;
}

struct Tree {
    list_index::Board board;
    ui::Node root{1000};
    Tree() {
        board.build(root);
        flush();
    }
    void flush() {
        board.update();
        board.child_4().update();
        board.child_5().update();
        board.child_6().update();
        board.update();
    }
    [[nodiscard]] std::string all() const {
        return texts(root);
    }
};

void test_index_in_and_out_of_range() {
    Tree tree;
    // Board: names[0], names[1] ?? "end"; Rows(held): rows[0].label, rows[0]?.hint ?? "none",
    // then every label; Rows(filtered to a non-empty hint); Picker: the entry count, then p0.
    check(tree.all() == "n0|n1|a|x|a|b|a|x|a|2|p0", "in range: " + tree.all());

    tree.board.set_at(1);
    tree.flush();
    check(tree.all() == "n1|end|b|a|b|none|a|2|p1",
          "past the end: the written fallback, the zero label, a present empty hint: " +
              tree.all());

    tree.board.set_at(5);
    tree.flush();
    check(tree.all() == "end|none|a|b|none|a|2|p0",
          "far out: zero values, and the switcher clamps with panels.length: " + tree.all());

    tree.board.set_at(-1);
    tree.flush();
    check(tree.all() == "n0|none|a|b|none|a|2|p0",
          "a negative index reads the fallbacks (and `at + 1` is back in range): " + tree.all());
}

void test_list_changes() {
    Tree tree;
    tree.board.set_names({"z"});
    tree.flush();
    check(tree.all().starts_with("z|end|"), "a shrunk list is read afresh: " + tree.all());
    tree.board.set_names({"p", "q", "r"});
    tree.flush();
    check(tree.all().starts_with("p|q|"), "a grown list is read afresh: " + tree.all());

    tree.board.set_rows({Row{.label = "c", .hint = "h"}});
    tree.flush();
    check(tree.all() == "p|q|c|h|c|c|h|c|2|p0",
          "a new record list reaches both the held and the filtered prop: " + tree.all());
    check(tree.board.child_4().rows().size() == 1 && tree.board.child_4().rows()[0].label == "c",
          "the held prop is the caller's list");
}

void test_prop_list_identity() {
    Tree tree;
    const Row* held = tree.board.child_4().rows().data();
    const Row* filtered = tree.board.child_5().rows().data();
    tree.board.set_at(1);
    tree.flush();
    tree.board.set_rows({Row{.label = "a", .hint = "x"}, Row{.label = "b", .hint = ""}});
    tree.flush();
    check(tree.board.child_4().rows().data() == held,
          "an unchanged record list prop keeps its storage (no copy while unchanged)");
    check(tree.board.child_5().rows().data() == filtered,
          "an unchanged filtered list is compared, not reassigned");
}

void test_teardown() {
    for (int round = 0; round < 3; ++round) {
        Tree tree;
        tree.board.mount();
        tree.board.set_at(round * 2);
        tree.flush();
        tree.board.unmount();
    }
    check(true, "build, update and teardown with reads in and out of range");
}

} // namespace

int main() {
    test_index_in_and_out_of_range();
    test_list_changes();
    test_prop_list_identity();
    test_teardown();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen list index runtime tests passed\n";
    return 0;
}

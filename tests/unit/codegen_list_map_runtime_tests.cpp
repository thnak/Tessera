// SPDX-License-Identifier: MIT
//
// End-to-end runtime proof of the value `.map`/`.reduce` forms (issue #1533) on the ADR-040
// generated bases, over the committed tests/golden/codegen/list_map bases (TSX in
// list_map_fixture.hpp): the Sum handler computes the ids with a value map and the total with
// reduce into state, the text positions show the chained indexed map and the mapped ids, and
// `snapshot_state` carries the same values the evaluator's `Value` model carries. No GPU.

#include "Board.hpp"
#include "Echo.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace ui = tessera::ui;
using list_map::gen::Row;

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

// Sends a Click to the scene Button under `root`: the Sum handler is wired to that node, and
// `dispatch_event_to` is the same entry the preview parity runner uses for a scripted click
// (and `codegen_runtime_tests` for a setter handler). The Button carries its own "Sum" label
// text, so the painted texts read `9|Sum|0|0` before the click and `9|Sum|6|6` after.
bool click_sum(ui::Node& root) {
    ui::Event click;
    click.type = ui::EventType::Click;
    click.pointer_kind = ui::PointerKind::Mouse;
    click.button = ui::PointerButton::Left;
    const auto find = [&](ui::Node& node, auto&& self) -> ui::Node* {
        for (const auto& child : node.children()) {
            if (child->element_kind() == ui::ElementKind::named("Button")) {
                return child.get();
            }
            if (ui::Node* found = self(*child, self)) {
                return found;
            }
        }
        return nullptr;
    };
    ui::Node* button = find(root, find);
    return button != nullptr && ui::dispatch_event_to(*button, click);
}

void test_board_map_and_reduce() {
    list_map::Board board;
    ui::Node root{2000};
    board.build(root);
    board.mount();
    board.update();

    // Before the click: the indexed map + reduce text is (0+3)+(1+1)+(2+2) = 9, the ids text is
    // the empty sum 0, and total is 0. The Button's own label reads between them.
    check(texts(root) == "9|Sum|0|0", "initial texts: " + texts(root));

    check(click_sum(root), "the Sum button reaches its handler");
    board.update();

    // After: ids = [3,1,2], total = 6; the texts read 9 | Sum | 6 | 6.
    check(texts(root) == "9|Sum|6|6", "after the click: " + texts(root));

    const ui::StateSnapshot snapshot = board.snapshot_state();
    bool saw_ids = false;
    bool saw_total = false;
    for (const ui::StateCell& cell : snapshot) {
        if (cell.name == "state::ids" && cell.is_list && cell.items.size() == 3) {
            saw_ids = true;
            check(std::holds_alternative<int>(cell.items[0]) &&
                      std::get<int>(cell.items[0]) == 3 &&
                  std::holds_alternative<int>(cell.items[1]) &&
                      std::get<int>(cell.items[1]) == 1 &&
                  std::holds_alternative<int>(cell.items[2]) &&
                      std::get<int>(cell.items[2]) == 2,
                  "snapshot ids are the mapped row ids");
        }
        if (cell.name == "state::total" && std::holds_alternative<int>(cell.value)) {
            saw_total = true;
            check(std::get<int>(cell.value) == 6, "snapshot total is the reduced sum");
        }
    }
    check(saw_ids && saw_total, "snapshot carries ids and total");
    board.unmount();
}

void test_echo_chain() {
    list_map::Echo echo;
    ui::Node root{3000};
    echo.build(root);
    echo.mount();
    echo.update();
    check(texts(root) == "Sum|0", "echo initial total: " + texts(root));

    // rows is a prop with no caller value yet, so the chain folds an empty list to its initial.
    check(click_sum(root), "the Echo Sum button reaches its handler");
    echo.update();
    check(texts(root) == "Sum|0", "an empty prop folds to the initial value: " + texts(root));
    echo.unmount();
}

void test_teardown() {
    for (int round = 0; round < 3; ++round) {
        list_map::Board board;
        ui::Node root{4000};
        board.build(root);
        board.mount();
        board.update();
        (void)click_sum(root);
        board.unmount();
    }
    check(true, "build, update and teardown with map/reduce writes");
}

} // namespace

int main() {
    test_board_map_and_reduce();
    test_echo_chain();
    test_teardown();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "codegen list map runtime tests passed\n";
    return 0;
}

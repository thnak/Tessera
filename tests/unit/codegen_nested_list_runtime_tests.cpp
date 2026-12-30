// SPDX-License-Identifier: MIT
//
// Lists inside lists on the mounted page (codegen_nested_list_emit, codegen_base/nested_list/
// App.tsx): rows keep their nodes and state across reorder, insert and delete at both levels,
// handlers and bindings read both loop variables, and an update touches only what changed.

#include "Board.hpp"
#include "Fading.hpp"
#include "Grid.hpp"
#include "Rows.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using demo::gen::Cell;
using demo::gen::Group;
using demo::gen::Task;
using tessera::ui::Node;

int failures = 0;

void expect(bool ok, std::string_view message) {
    if (!ok) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void collect(const Node& node, std::string& out) {
    if (node.paint_data().has_value() && !node.paint_data()->text.empty()) {
        out += (out.empty() ? "" : "|") + node.paint_data()->text;
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

void expect_texts(const Node& root, std::string_view expected, std::string_view message) {
    std::string actual;
    collect(root, actual);
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected \"" << expected
                                << "\"\n  got      \"" << actual << "\"\n";
        ++failures;
    }
}

// The first node, depth first, whose own text is `text`.
Node* find_text(Node& node, std::string_view text) {
    if (node.paint_data().has_value() && node.paint_data()->text == text) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (Node* found = find_text(*child, text)) {
            return found;
        }
    }
    return nullptr;
}

// The `<li>` of a cell row is the parent of the row's label.
Node* row_of(Node& root, std::string_view label) {
    Node* text = find_text(root, label);
    return text == nullptr ? nullptr : text->parent();
}

void click(Node* node) {
    expect(node != nullptr, "the clicked node exists");
    if (node == nullptr) {
        return;
    }
    tessera::ui::Event event;
    event.type = tessera::ui::EventType::Click;
    tessera::ui::dispatch_event_to(*node, event);
}

void collect_ids(const Node& node, std::set<tessera::ui::NodeId>& ids, bool& unique) {
    unique = ids.insert(node.id()).second && unique;
    for (const auto& child : node.children()) {
        collect_ids(*child, ids, unique);
    }
}

Group group(std::string id, std::vector<Cell> cells) {
    Group made;
    made.id = id;
    made.title = "T" + id;
    made.cells = std::move(cells);
    return made;
}

Cell cell(std::string id, bool hot = false) {
    Cell made;
    made.id = id;
    made.label = "L" + id;
    made.hot = hot;
    return made;
}

struct Page {
    tessera::ui::UpdateScheduler scheduler;
    Node root;
    demo::Board board;

    Page() {
        board.build(root);
        board.attach_scheduler(scheduler);
        board.mount();
    }
    void flush() {
        (void)scheduler.flush();
    }
    void show(std::vector<Group> groups) {
        board.set_groups(std::move(groups));
        flush();
    }
};

void keyed_reconcile_at_both_levels() {
    Page page;
    page.show({group("A", {cell("a1"), cell("a2", true)}), group("B", {cell("b1")})});
    expect_texts(page.root, "TA|TA:La1|a1=0|TA:La2|a2=0|A hot|TB|TB:Lb1|b1=0",
                 "both levels render, reading both loop variables");

    // State in a row's component instance.
    click(find_text(page.root, "a1=0")->parent());
    page.flush();
    click(find_text(page.root, "a1=1")->parent());
    page.flush();
    Node* a1 = row_of(page.root, "TA:La1");
    Node* a2 = row_of(page.root, "TA:La2");
    Node* b1 = row_of(page.root, "TB:Lb1");

    // Outer reorder and inner reorder in one update.
    page.show({group("B", {cell("b1")}), group("A", {cell("a2", true), cell("a1")})});
    // The counter's click bubbles to the row, so the last handler run shows at the end.
    expect_texts(page.root, "TB|TB:Lb1|b1=0|TA|TA:La2|a2=0|A hot|TA:La1|a1=2|A/a1/0/0",
                 "reorder at both levels keeps each row's state");
    expect(row_of(page.root, "TA:La1") == a1 && row_of(page.root, "TA:La2") == a2 &&
               row_of(page.root, "TB:Lb1") == b1,
           "reorder moves the same nodes");

    // Handlers read both keys and both indices, as they are now.
    click(a1);
    page.flush();
    expect(page.board.last() == "A/a1/1/1", "the handler sees the row's current loop values");
    click(a2);
    page.flush();
    expect(page.board.last() == "A/a2/1/0", "a second row has its own values");

    // Inner insert and delete; outer insert.
    page.show(
        {group("C", {cell("c1")}), group("B", {}), group("A", {cell("a0"), cell("a1", true)})});
    expect_texts(page.root, "TC|TC:Lc1|c1=0|TB|TA|TA:La0|a0=0|TA:La1|a1=2|A hot|A/a2/1/0",
                 "insert and delete at both levels");
    expect(row_of(page.root, "TA:La1") == a1, "the surviving row keeps its node");
    click(a1);
    page.flush();
    expect(page.board.last() == "A/a1/2/1", "indices follow the insert");

    bool unique = true;
    std::set<tessera::ui::NodeId> ids;
    collect_ids(page.root, ids, unique);
    expect(unique, "every live node has its own id");

    // A removed outer row takes its inner rows off the page with it.
    page.show({group("A", {cell("a1")})});
    expect_texts(page.root, "TA|TA:La1|a1=2|A/a1/2/1", "outer delete");
    // Deleting an inner row drops its state.
    page.show({group("A", {})});
    page.show({group("A", {cell("a1")})});
    expect_texts(page.root, "TA|TA:La1|a1=0|A/a1/2/1", "a deleted inner row comes back new");
}

void parked_outer_row_keeps_inner_rows() {
    Page page;
    page.show({group("A", {cell("a1")}), group("B", {cell("b1")})});
    click(find_text(page.root, "a1=0")->parent());
    page.flush();
    Node* a1 = row_of(page.root, "TA:La1");
    page.show({group("B", {cell("b1")})});
    page.show({group("A", {cell("a1")}), group("B", {cell("b1")})});
    expect_texts(page.root, "TA|TA:La1|a1=1|TB|TB:Lb1|b1=0|A/a1/0/0",
                 "a parked outer row returns with its inner rows");
    expect(row_of(page.root, "TA:La1") == a1, "and with the same nodes");
    // The revived instance is on the scheduler again.
    click(find_text(page.root, "a1=1")->parent());
    page.flush();
    expect(find_text(page.root, "a1=2") != nullptr, "the revived inner instance updates");
}

void updates_touch_only_what_changed() {
    Page page;
    page.show({group("A", {cell("a1"), cell("a2")}), group("B", {cell("b1")})});
    Node* a1 = row_of(page.root, "TA:La1");
    Node* b1 = row_of(page.root, "TB:Lb1");
    page.root.clear_subtree_dirty(tessera::ui::Dirty::Paint);
    Group changed = group("A", {cell("a1"), cell("a2")});
    changed.cells[1].label = "new";
    page.show({changed, group("B", {cell("b1")})});
    expect(row_of(page.root, "TA:new") != nullptr, "the changed label is shown");
    const auto paint_dirty = [](const Node& node) {
        return tessera::ui::has_any(node.subtree_dirty(), tessera::ui::Dirty::Paint);
    };
    expect(!paint_dirty(*a1) && !paint_dirty(*b1), "unchanged inner rows are not repainted");
    expect(paint_dirty(*row_of(page.root, "TA:new")), "the changed inner row is");

    // A state cell read only inside the inner template reaches every row, in place.
    page.board.set_suffix("!");
    page.flush();
    expect(row_of(page.root, "TA:La1!") == a1 && row_of(page.root, "TB:Lb1!") == b1,
           "a binding on component state updates the inner rows without rebuilding them");

    // The hot branch of an inner row.
    changed.cells[0].hot = true;
    page.show({changed, group("B", {cell("b1")})});
    expect(find_text(page.root, "A hot") != nullptr, "an inner conditional shows");
}

void derived_inner_source_groups_by_outer_item() {
    Page page;
    page.show({group("A", {}), group("B", {})});
    const auto task = [](std::string id, std::string owner) {
        Task made;
        made.id = id;
        made.owner = std::move(owner);
        made.text = "do " + id;
        return made;
    };
    page.board.set_tasks({task("1", "A"), task("2", "B"), task("3", "A")});
    page.flush();
    expect_texts(page.root, "TA|A+do 1|A+do 3|TB|B+do 2", "a filtered inner list groups");
    Node* three = find_text(page.root, "A+do 3");
    page.board.set_tasks({task("3", "A"), task("1", "A"), task("2", "A")});
    page.flush();
    expect_texts(page.root, "TA|A+do 3|A+do 1|A+do 2|TB", "the grouping follows its inputs");
    expect(find_text(page.root, "A+do 3") == three, "a kept task keeps its node");
}

void inner_callback_props_read_both_levels() {
    Page page;
    page.show({group("A", {cell("a1"), cell("a2")}), group("B", {cell("b1")})});
    click(find_text(page.root, "a2=0")->parent());
    page.flush();
    expect(page.board.picked() == "A+a2+1", "an inner instance's callback reads both loop values");
    page.show({group("A", {cell("a2"), cell("a1")})});
    click(find_text(page.root, "a2=1")->parent());
    page.flush();
    expect(page.board.picked() == "A+a2+0", "and follows the row's new index");
}

// A windowed outer list realizes rows with their inner lists, and a virtual collection and a
// presence list hold lists in their rows.
void other_outer_lists_hold_inner_lists() {
    Node grid_root;
    demo::Grid grid;
    grid.build(grid_root);
    grid.mount();
    grid.set_groups({group("A", {cell("a1"), cell("a2")})});
    grid.update();
    expect(find_text(grid_root, "La2") != nullptr, "a windowed row builds its inner list");
    // A list member of the outer record, keyed by the inner index (a row of months).
    Group months = group("A", {cell("a1"), cell("a2")});
    months.marks = {"m", "n"};
    grid.set_groups({months});
    grid.update();
    Node* second = find_text(grid_root, "n2");
    expect(second != nullptr && second->class_name().find("now") != std::string_view::npos,
           "an inner list over a member");
    months.marks = {"m", "q"};
    grid.set_groups({months});
    grid.update();
    expect(find_text(grid_root, "q2") == second, "and repaints the changed cell in place");
    grid.set_groups({group("A", {cell("a2")})});
    grid.update();
    expect(find_text(grid_root, "La1") == nullptr && find_text(grid_root, "La2") != nullptr,
           "and reconciles it");

    Node rows_root;
    demo::Rows rows;
    rows.build(rows_root);
    rows.mount();
    rows.set_groups({group("A", {cell("a1")}), group("B", {cell("b1")})});
    rows.update();
    rows.apply_virtual_1(0, 2);
    expect(find_text(rows_root, "b1=0") != nullptr, "a virtual row builds its inner list");
    rows.apply_virtual_1(1, 2);
    expect(find_text(rows_root, "a1=0") == nullptr, "a recycled virtual row releases its own");
    rows.unmount();

    Node fading_root;
    demo::Fading fading;
    fading.build(fading_root);
    fading.mount();
    fading.set_groups({group("A", {cell("a1")})});
    fading.update();
    expect(find_text(fading_root, "a1=0") != nullptr, "a presence row builds its inner list");
    fading.set_groups({});
    fading.update();
    fading.unmount();
}

void unmount_releases_inner_instances() {
    Page page;
    page.show({group("A", {cell("a1")})});
    page.board.unmount();
    page.board.detach_scheduler(page.scheduler);
}

} // namespace

int main() {
    keyed_reconcile_at_both_levels();
    parked_outer_row_keeps_inner_rows();
    updates_touch_only_what_changed();
    derived_inner_source_groups_by_outer_item();
    inner_callback_props_read_both_levels();
    other_outer_lists_hold_inner_lists();
    unmount_releases_inner_instances();
    return failures == 0 ? 0 : 1;
}

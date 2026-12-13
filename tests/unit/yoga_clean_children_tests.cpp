// SPDX-License-Identifier: MIT
//
// Yoga fork patch 14 (third_party/yoga/PATCHES.md): a column container whose dirty children are
// size-stable keeps the result of its last pass and lays out only those children. This file checks
//
//   * the skip happens where it should (no node but the dirty rows and their descendants is
//     visited, only they raise hasNewLayout) and not where it must not (auto-height rows, a changed
//     row style, a changed child list, wrap, percentages, absolute descendants);
//   * equivalence: after every step of a randomized sequence of edits (structure, style, sizes,
//     inserts, removals, touches that change nothing) the incrementally updated tree has the same
//     boxes as a tree built from scratch with the same final state, which runs the full algorithm.
//
// The layout uses one config with the point scale factor 0, as the engine does.

#include "tessera/testing/err_stream.hpp"
#include "yoga_clean_children_fixture.hpp"

namespace {

using namespace yct;

// A dirty fixed-height row leaves every other row unvisited and without a new layout.
void skips_clean_rows(bool wrapped) {
    Spec spec = table(3000, 2, wrapped);
    Live live = build(spec);
    layout(live);
    clear_new_layout(live.root);
    visits().clear();
    const std::uint64_t keeps = yg::cleanChildrenKeeps();
    const std::uint64_t relayouts = yg::cleanChildrenRelayouts();

    touch(live, 17);
    touch(live, 1500);
    touch(live, 2999);
    YGNodeCalculateLayout(live.root, YGUndefined, YGUndefined, YGDirectionLTR);

    check(yg::cleanChildrenKeeps() > keeps, "the body keeps its result");
    check(yg::cleanChildrenRelayouts() - relayouts == 3, "three dirty rows are laid out in place");
    int rows_visited = 0;
    int rows_new = 0;
    for (std::size_t i = 0; i < live.rows.size(); ++i) {
        rows_visited += visited(live.rows[i]) > 0 ? 1 : 0;
        rows_new += YGNodeGetHasNewLayout(live.rows[i]) ? 1 : 0;
    }
    check(rows_visited == 3, "only the three dirty rows are visited");
    check(rows_new == 3, "only the three dirty rows raise hasNewLayout");
    check(visited(live.rows[17]) > 0 && visited(live.rows[2999]) > 0,
          "the dirty rows are the ones visited");
    check(YGNodeGetHasNewLayout(live.body), "the body raises hasNewLayout");
    int holders_clean = 0;
    for (YGNodeRef holder : live.holders) {
        holders_clean += YGNodeIsDirty(holder) ? 0 : 1;
    }
    check(holders_clean == static_cast<int>(live.holders.size()),
          "every holder is clean afterwards");
    check(matches_fresh(live, spec), "boxes match a fresh layout after touching three rows");
    free_live(live);
}

// A row whose content decides its size, a changed row style, a changed child list, and the other
// disqualifiers run the full pass; the boxes are right either way.
void falls_back() {
    {
        Spec spec = table(50);
        spec.rows[10].mode = 2;
        Live live = build(spec);
        layout(live);
        visits().clear();
        spec.rows[10].leaves.push_back(Leaf{30.0f, 40.0f, false});
        YGNodeInsertChild(live.rows[10], make_leaf(spec.rows[10].leaves.back()), 2);
        check(matches_fresh(live, spec), "an auto-height row grows its body");
        check(all_rows_visited(live), "an auto-height row runs the full pass");
        free_live(live);
    }
    {
        Spec spec = table(50);
        Live live = build(spec);
        layout(live);
        visits().clear();
        spec.rows[5].height = 60.0f;
        YGNodeStyleSetHeight(live.rows[5], 60.0f);
        check(matches_fresh(live, spec), "a row's own style change moves the rows below it");
        check(all_rows_visited(live), "a style change on a row runs the full pass");
        free_live(live);
    }
    {
        Spec spec = table(50);
        Live live = build(spec);
        layout(live);
        visits().clear();
        YGNodeRef extra = YGNodeNewWithConfig(config());
        Row row = fixed_row(1);
        style_row(extra, row);
        YGNodeRef extra_leaf = make_leaf(row.leaves[0]);
        YGNodeInsertChild(extra, extra_leaf, 0);
        YGNodeInsertChild(live.body, extra, 25);
        spec.rows.insert(spec.rows.begin() + 25, row);
        live.holders.insert(live.holders.begin() + 25, extra);
        live.rows.insert(live.rows.begin() + 25, extra);
        live.leaves.insert(live.leaves.begin() + 25, {extra_leaf});
        check(matches_fresh(live, spec), "an inserted row");
        check(all_rows_visited(live), "a changed child list runs the full pass");
        free_live(live);
    }
    {
        Spec spec = table(50);
        spec.body_wrap = 1;
        spec.body_height = 400.0f;
        Live live = build(spec);
        layout(live);
        visits().clear();
        touch(live, 3);
        check(matches_fresh(live, spec), "a wrapping body");
        check(all_rows_visited(live), "a wrapping body runs the full pass");
        free_live(live);
    }
    {
        Spec spec = table(50);
        spec.body_padding_percent = 5.0f;
        Live live = build(spec);
        layout(live);
        visits().clear();
        touch(live, 3);
        check(matches_fresh(live, spec), "a body with a percentage padding");
        check(all_rows_visited(live), "a percentage padding runs the full pass");
        free_live(live);
    }
    {
        Spec spec = table(50);
        spec.rows[7].leaves[0].absolute = true;
        Live live = build(spec);
        layout(live);
        visits().clear();
        touch(live, 7);
        check(matches_fresh(live, spec), "a row with an absolute child");
        check(all_rows_visited(live), "an absolute descendant runs the full pass");
        free_live(live);
    }
    {
        Spec spec = table(50);
        spec.rows[7].mode = 3;
        spec.body_height = 3000.0f;
        Live live = build(spec);
        layout(live);
        touch(live, 7);
        check(matches_fresh(live, spec), "a growing row in a taller body");
        free_live(live);
    }
}

// A measure pass that kept the result does not mark the body visited: the layout call of the same
// frame still has to lay out the dirty row, or its descendants stay as they were.
void layout_reaches_the_dirty_row() {
    Spec spec = table(40);
    Live live = build(spec);
    layout(live);
    YGNodeStyleSetWidth(live.rows[4], 90.0f);
    spec.rows[4].mode = 1;
    spec.rows[4].width = 90.0f;
    check(matches_fresh(live, spec), "a row that becomes fixed-width");
    // Now a leaf inside a size-stable row changes size: the row's children move, the row does not.
    spec.rows[9].leaves[1].height = 33.0f;
    YGNodeStyleSetHeight(live.leaves[9][1], 33.0f);
    const std::uint64_t keeps = yg::cleanChildrenKeeps();
    check(matches_fresh(live, spec), "a leaf of a fixed-height row changes size");
    check(yg::cleanChildrenKeeps() > keeps, "that is a kept pass");
    check(YGNodeLayoutGetHeight(live.leaves[9][1]) == 33.0f, "the leaf has its new height");
    free_live(live);
}

} // namespace

int main(int argc, char** argv) {
    (void)argv;
    if (argc > 1) {
        yg::setCleanChildrenEnabled(
            false); // diagnosis: the same edits through the full algorithm only
    }
    count_visits();
    skips_clean_rows(false);
    skips_clean_rows(true);
    falls_back();
    layout_reaches_the_dirty_row();
    for (unsigned seed = 1; seed <= 60; ++seed) {
        fuzz(seed, 120);
    }
    if (failures == 0) {
        tessera::testing::out() << "yoga_clean_children_tests: ok\n";
    }
    return failures == 0 ? 0 : 1;
}

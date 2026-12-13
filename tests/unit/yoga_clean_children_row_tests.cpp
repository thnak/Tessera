// SPDX-License-Identifier: MIT
//
// Yoga fork patch 17 (third_party/yoga/PATCHES.md): the patch-14 clean-children keep extended
// to row direction. This file checks
//
//   * the skip happens where it should (a dirty fixed-size item in a no-wrap row leaves every
//     other item unvisited and without a new layout, wrapped items included) and not where it
//     must not (auto-width items, a changed item style, a changed item list, wrap, percentages,
//     absolute descendants, baseline alignment of the owner via align-items or align-self, a
//     reference-baseline item, and a baseline function under a dirty item - the case a column
//     never has to consider);
//   * equivalence: after every step of a randomized sequence of edits on row trees the
//     incrementally updated tree has the same boxes as a tree built from scratch.
//
// A row-direction interpretation of the column fixture's hazard: an item whose width is decided
// by its content changes size when a leaf changes; the leaf resize case below puts a growing
// leaf in an auto-width item so the fallback must move the following items.
//
// The layout uses one config with the point scale factor 0, as the engine does.

#include "tessera/testing/err_stream.hpp"
#include "yoga_clean_children_row_fixture.hpp"

namespace {

using namespace yrt;

// A dirty fixed-size item leaves every other item unvisited and without a new layout.
void skips_clean_items(bool wrapped) {
    Spec spec = bar(3000, 2, wrapped);
    Live live = build(spec);
    layout(live);
    clear_new_layout(live.root);
    visits().clear();
    const std::uint64_t keeps = yg::cleanChildrenKeeps();

    touch(live, 17);
    touch(live, 1500);
    touch(live, 2999);
    YGNodeCalculateLayout(live.root, YGUndefined, YGUndefined, YGDirectionLTR);

    check(yg::cleanChildrenKeeps() > keeps, "the row bar keeps its result");
    int items_visited = 0;
    int items_new = 0;
    for (std::size_t i = 0; i < live.items.size(); ++i) {
        items_visited += visited(live.items[i]) > 0 ? 1 : 0;
        items_new += YGNodeGetHasNewLayout(live.items[i]) ? 1 : 0;
    }
    check(items_visited == 3, "only the three dirty items are visited");
    check(items_new == 3, "only the three dirty items raise hasNewLayout");
    check(visited(live.items[17]) > 0 && visited(live.items[2999]) > 0,
          "the dirty items are the ones visited");
    check(YGNodeGetHasNewLayout(live.body), "the row bar raises hasNewLayout");
    int holders_clean = 0;
    for (YGNodeRef holder : live.holders) {
        holders_clean += YGNodeIsDirty(holder) ? 0 : 1;
    }
    check(holders_clean == static_cast<int>(live.holders.size()),
          "every holder is clean afterwards");
    check(matches_fresh(live, spec), "boxes match a fresh layout after touching three items");
    free_live(live);
}

// A content-sized item, a changed item style, a changed child list, and the other disqualifiers
// run the full pass; the boxes are right either way.
void falls_back() {
    {
        // Auto-width item: a leaf grows, the item and everything after it moves.
        Spec spec = bar(50);
        spec.items[10].mode = 1;
        Live live = build(spec);
        layout(live);
        visits().clear();
        spec.items[10].leaves.push_back(Leaf{30.0f, 40.0f, false, 0.0f});
        YGNodeInsertChild(live.items[10], make_leaf(spec.items[10].leaves.back()), 2);
        check(matches_fresh(live, spec), "an auto-width item grows its bar");
        check(all_items_visited(live), "an auto-width item runs the full pass");
        free_live(live);
    }
    {
        Spec spec = bar(50);
        Live live = build(spec);
        layout(live);
        visits().clear();
        spec.items[5].width = 120.0f;
        YGNodeStyleSetWidth(live.items[5], 120.0f);
        check(matches_fresh(live, spec), "an item's own style change moves the items after it");
        check(all_items_visited(live), "a style change on an item runs the full pass");
        free_live(live);
    }
    {
        Spec spec = bar(50);
        Live live = build(spec);
        layout(live);
        visits().clear();
        YGNodeRef extra = YGNodeNewWithConfig(config());
        Item item = fixed_item(1);
        style_item(extra, item);
        YGNodeRef extra_leaf = make_leaf(item.leaves[0]);
        YGNodeInsertChild(extra, extra_leaf, 0);
        YGNodeInsertChild(live.body, extra, 25);
        spec.items.insert(spec.items.begin() + 25, item);
        live.holders.insert(live.holders.begin() + 25, extra);
        live.items.insert(live.items.begin() + 25, extra);
        live.leaves.insert(live.leaves.begin() + 25, {extra_leaf});
        check(matches_fresh(live, spec), "an inserted item");
        check(all_items_visited(live), "a changed child list runs the full pass");
        free_live(live);
    }
    {
        Spec spec = bar(50);
        spec.body_wrap = 1;
        spec.body_width = 400.0f;
        Live live = build(spec);
        layout(live);
        visits().clear();
        touch(live, 3);
        check(matches_fresh(live, spec), "a wrapping bar");
        check(all_items_visited(live), "a wrapping bar runs the full pass");
        free_live(live);
    }
    {
        Spec spec = bar(50);
        spec.body_padding_percent = 5.0f;
        Live live = build(spec);
        layout(live);
        visits().clear();
        touch(live, 3);
        check(matches_fresh(live, spec), "a bar with a percentage padding");
        check(all_items_visited(live), "a percentage padding runs the full pass");
        free_live(live);
    }
    {
        Spec spec = bar(50);
        spec.items[7].leaves[0].absolute = true;
        Live live = build(spec);
        layout(live);
        visits().clear();
        touch(live, 7);
        check(matches_fresh(live, spec), "an item with an absolute child");
        check(all_items_visited(live), "an absolute descendant runs the full pass");
        free_live(live);
    }
    {
        // The owner aligns by baseline: positions follow baselines, not sizes.
        Spec spec = bar(50);
        spec.body_align_items = 1;
        spec.items[7].height = 90.0f;
        spec.items[8].height = 30.0f;
        Live live = build(spec);
        layout(live);
        visits().clear();
        touch(live, 7);
        check(matches_fresh(live, spec), "a baseline-aligned bar");
        check(all_items_visited(live), "baseline alignment of the owner runs the full pass");
        free_live(live);
    }
    {
        // One baseline-aligned item (align-self) puts the owner in baseline layout.
        Spec spec = bar(50);
        spec.items[7].mode = 3;
        spec.items[8].height = 30.0f;
        Live live = build(spec);
        layout(live);
        visits().clear();
        touch(live, 7);
        check(matches_fresh(live, spec), "a bar with a baseline-aligned item");
        check(all_items_visited(live), "a baseline-aligned item runs the full pass");
        free_live(live);
    }
    {
        // A reference-baseline item: the owner's step 8 reads it as the line baseline.
        Spec spec = bar(50);
        spec.items[7].mode = 4;
        spec.items[8].height = 30.0f;
        Live live = build(spec);
        layout(live);
        visits().clear();
        touch(live, 7);
        check(matches_fresh(live, spec), "a bar with a reference-baseline item");
        check(all_items_visited(live), "a reference-baseline item runs the full pass");
        free_live(live);
    }
    {
        // A baseline function under a dirty item: calculateBaseline descends into the item.
        Spec spec = bar(50);
        spec.items[7].leaves[0].baseline_fn = 1.0f;
        Live live = build(spec);
        layout(live);
        visits().clear();
        touch(live, 7);
        check(matches_fresh(live, spec), "a bar with a baseline function under a dirty item");
        check(all_items_visited(live), "a baseline function under a dirty item runs the full pass");
        free_live(live);
    }
    {
        Spec spec = bar(50);
        spec.items[7].mode = 2; // flex-grow in the bar's main axis
        spec.body_width = 6000.0f;
        Live live = build(spec);
        layout(live);
        touch(live, 7);
        check(matches_fresh(live, spec), "a growing item in a wider bar");
        free_live(live);
    }
}

// The row analogue of the column fixture's layout_reaches_the_dirty_row: a measure call from a
// dirty ancestor must not swallow the layout call that still has to lay out the dirty item.
void layout_reaches_the_dirty_item() {
    Spec spec = bar(40);
    Live live = build(spec);
    layout(live);
    YGNodeStyleSetWidth(live.items[4], YGUndefined);
    spec.items[4].mode = 1;
    spec.items[4].width = 0.0f; // unused in mode 1 (no width style)
    check(matches_fresh(live, spec), "an item that becomes auto-width");
    YGNodeStyleSetWidth(live.items[4], 90.0f);
    spec.items[4].mode = 0;
    spec.items[4].width = 90.0f;
    check(matches_fresh(live, spec), "an item that becomes fixed-width");
    // Now a leaf inside a size-stable item changes size: the item's children move, it does not.
    spec.items[9].leaves[1].width = 33.0f;
    YGNodeStyleSetWidth(live.leaves[9][1], 33.0f);
    const std::uint64_t keeps = yg::cleanChildrenKeeps();
    check(matches_fresh(live, spec), "a leaf of a fixed-width item changes size");
    check(yg::cleanChildrenKeeps() > keeps, "that is a kept pass");
    check(YGNodeLayoutGetWidth(live.leaves[9][1]) == 33.0f, "the leaf has its new width");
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
    skips_clean_items(false);
    skips_clean_items(true);
    falls_back();
    layout_reaches_the_dirty_item();
    for (unsigned seed = 1; seed <= 60; ++seed) {
        fuzz(seed, 120);
    }
    if (failures == 0) {
        tessera::testing::out() << "yoga_clean_children_row_tests: ok\n";
    }
    return failures == 0 ? 0 : 1;
}

// SPDX-License-Identifier: MIT
//
// Randomized edits for the Yoga row clean-children tests (patch 17): after every step the
// incrementally edited tree must have the same boxes as one built from scratch with the same
// final state. Seeded std::mt19937, as the column fixture's fuzz (deterministic per seed).

#include "tessera/testing/err_stream.hpp"
#include "yoga_clean_children_row_fixture.hpp"

namespace yrt {

// Randomized edits against a layout built from scratch after every step.
void fuzz(unsigned seed, std::size_t steps) {
    std::mt19937 rng(seed);
    auto pick = [&](std::size_t bound) {
        return static_cast<std::size_t>(rng() % static_cast<unsigned>(bound));
    };
    auto size = [&](float low, float span) {
        return low + static_cast<float>(pick(static_cast<std::size_t>(span)));
    };

    Spec spec;
    const std::size_t initial = 20 + pick(120);
    for (std::size_t i = 0; i < initial; ++i) {
        Item item = fixed_item(pick(4));
        const std::size_t kind = pick(20);
        // Mostly fixed; occasionally the row hazards (auto width, grow, baseline, reference).
        item.mode = kind == 0 ? 1 : (kind == 1 ? 2 : (kind == 2 ? 3 : (kind == 3 ? 4 : 0)));
        item.width = size(30.0f, 60.0f);
        item.height = size(20.0f, 40.0f);
        item.margin = pick(4) == 0 ? size(1.0f, 4.0f) : 0.0f;
        item.wrapped = pick(2) == 0;
        if (pick(12) == 0 && !item.leaves.empty()) {
            item.leaves[0].baseline_fn = 1.0f; // a baseline function under the item
        }
        spec.items.push_back(item);
    }
    if (pick(4) == 0) {
        spec.body_align_items = 1; // baseline-aligned owner: never keeps
    }
    if (pick(5) == 0) {
        spec.body_wrap = 1;
        spec.body_height = 1000.0f;
    }
    Live live = build(spec);
    layout(live);
    const std::uint64_t keeps = yg::cleanChildrenKeeps();

    for (std::size_t step = 0; step < steps; ++step) {
        const std::size_t edits = 1 + pick(3);
        for (std::size_t e = 0; e < edits; ++e) {
            if (spec.items.empty()) {
                break;
            }
            const std::size_t r = pick(spec.items.size());
            Item& item = spec.items[r];
            switch (pick(16)) {
            case 0:
            case 1:
            case 2:
                touch(live, r); // dirties the item, changes nothing: the case that is kept
                break;
            case 3: {
                const Leaf leaf{size(5.0f, 30.0f), size(5.0f, 30.0f), pick(12) == 0,
                                pick(14) == 0 ? 1.0f : 0.0f};
                item.leaves.push_back(leaf);
                YGNodeRef node = make_leaf(leaf);
                YGNodeInsertChild(live.items[r], node, live.leaves[r].size());
                live.leaves[r].push_back(node);
                break;
            }
            case 4:
                if (!item.leaves.empty()) {
                    item.leaves.pop_back();
                    YGNodeRemoveChild(live.items[r], live.leaves[r].back());
                    YGNodeFree(live.leaves[r].back());
                    live.leaves[r].pop_back();
                }
                break;
            case 5:
                if (!item.leaves.empty()) {
                    const std::size_t l = pick(item.leaves.size());
                    item.leaves[l].width = size(5.0f, 40.0f);
                    YGNodeStyleSetWidth(live.leaves[r][l], item.leaves[l].width);
                }
                break;
            case 6:
                item.width = size(30.0f, 60.0f);
                if (item.mode != 1) {
                    YGNodeStyleSetWidth(live.items[r], item.width);
                }
                break;
            case 7: {
                Item inserted = fixed_item(pick(3));
                inserted.mode = pick(6) == 0 ? 1 : 0;
                inserted.width = size(30.0f, 60.0f);
                inserted.height = size(20.0f, 40.0f);
                YGNodeRef node = YGNodeNewWithConfig(config());
                style_item(node, inserted);
                std::vector<YGNodeRef> leaves;
                for (const Leaf& leaf : inserted.leaves) {
                    YGNodeRef l = make_leaf(leaf);
                    YGNodeInsertChild(node, l, leaves.size());
                    leaves.push_back(l);
                }
                inserted.wrapped = pick(2) == 0;
                YGNodeRef holder = hold(node, inserted.wrapped);
                YGNodeInsertChild(live.body, holder, r);
                spec.items.insert(spec.items.begin() + static_cast<std::ptrdiff_t>(r), inserted);
                live.holders.insert(live.holders.begin() + static_cast<std::ptrdiff_t>(r), holder);
                live.items.insert(live.items.begin() + static_cast<std::ptrdiff_t>(r), node);
                live.leaves.insert(live.leaves.begin() + static_cast<std::ptrdiff_t>(r),
                                   std::move(leaves));
                break;
            }
            case 8:
                if (spec.items.size() > 3) {
                    YGNodeRemoveChild(live.body, live.holders[r]);
                    YGNodeFreeRecursive(live.holders[r]);
                    spec.items.erase(spec.items.begin() + static_cast<std::ptrdiff_t>(r));
                    live.holders.erase(live.holders.begin() + static_cast<std::ptrdiff_t>(r));
                    live.items.erase(live.items.begin() + static_cast<std::ptrdiff_t>(r));
                    live.leaves.erase(live.leaves.begin() + static_cast<std::ptrdiff_t>(r));
                }
                break;
            case 9:
                spec.body_width = pick(2) == 0 ? 4000.0f : 3000.0f;
                YGNodeStyleSetWidth(live.body, spec.body_width);
                break;
            case 10:
                if (!item.leaves.empty()) {
                    const std::size_t l = pick(item.leaves.size());
                    item.leaves[l].absolute = !item.leaves[l].absolute;
                    YGNodeStyleSetPositionType(live.leaves[r][l], item.leaves[l].absolute
                                                                      ? YGPositionTypeAbsolute
                                                                      : YGPositionTypeRelative);
                    const float left = item.leaves[l].absolute ? 3.0f : YGUndefined;
                    const float top = item.leaves[l].absolute ? 4.0f : YGUndefined;
                    YGNodeStyleSetPosition(live.leaves[r][l], YGEdgeLeft, left);
                    YGNodeStyleSetPosition(live.leaves[r][l], YGEdgeTop, top);
                }
                break;
            case 11:
                if (!item.leaves.empty()) {
                    const std::size_t l = pick(item.leaves.size());
                    const bool on = item.leaves[l].baseline_fn <= 0.0f;
                    item.leaves[l].baseline_fn = on ? 1.0f : 0.0f;
                    if (on) {
                        YGNodeSetBaselineFunc(live.leaves[r][l], leaf_baseline);
                    } else {
                        YGNodeSetBaselineFunc(live.leaves[r][l], nullptr);
                    }
                    // Patch 17 dirties on a baseline-function change (YGNode.cpp), so the
                    // toggle alone is a legal edit.
                }
                break;
            case 12:
                // A leaf joins and leaves: a baseline subtree can arrive under a size-stable
                // item without its style changing (the patch 17 hazard).
                touch_node(live.leaves[r].empty() ? live.items[r]
                                                  : live.leaves[r][pick(item.leaves.size())]);
                break;
            case 13:
                item.margin = pick(3) == 0 ? size(1.0f, 5.0f) : 0.0f;
                YGNodeStyleSetMargin(live.items[r], YGEdgeEnd, item.margin);
                break;
            case 14:
                // The owner's baseline alignment toggles (style change on the owner).
                spec.body_align_items = spec.body_align_items == 1 ? 0 : 1;
                YGNodeStyleSetAlignItems(live.body, spec.body_align_items == 1 ? YGAlignBaseline
                                                                               : YGAlignFlexStart);
                break;
            default:
                break; // a pass with nothing dirty
            }
        }
        if (!matches_fresh(live, spec)) {
            tessera::testing::err() << "FAIL: row fuzz seed " << seed << " step " << step
                                    << " differs from a fresh layout\n";
            ++failures;
            break;
        }
    }
    check(yg::cleanChildrenKeeps() > keeps, "the row fuzz run kept some passes");
    free_live(live);
}

} // namespace yrt

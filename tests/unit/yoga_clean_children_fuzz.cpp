// SPDX-License-Identifier: MIT
//
// Randomized edits for the Yoga clean-children tests: after every step the incrementally edited
// tree must have the same boxes as one built from scratch with the same final state.

#include "tessera/testing/err_stream.hpp"
#include "yoga_clean_children_fixture.hpp"

namespace yct {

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
        Row row = fixed_row(pick(4));
        const std::size_t kind = pick(10);
        row.mode = kind == 0 ? 2 : (kind == 1 ? 1 : (kind == 2 ? 3 : 0));
        row.height = size(20.0f, 40.0f);
        row.margin = pick(4) == 0 ? size(1.0f, 4.0f) : 0.0f;
        row.wrapped = pick(2) == 0;
        spec.rows.push_back(row);
    }
    if (pick(3) == 0) {
        spec.body_height = size(200.0f, 400.0f);
    }
    Live live = build(spec);
    layout(live);
    const std::uint64_t keeps = yg::cleanChildrenKeeps();

    for (std::size_t step = 0; step < steps; ++step) {
        const std::size_t edits = 1 + pick(3);
        for (std::size_t e = 0; e < edits; ++e) {
            if (spec.rows.empty()) {
                break;
            }
            const std::size_t r = pick(spec.rows.size());
            Row& row = spec.rows[r];
            switch (pick(14)) {
            case 0:
            case 1:
            case 2:
                touch(live, r); // dirties the row, changes nothing: the case that is kept
                break;
            case 3: {
                const Leaf leaf{size(5.0f, 30.0f), size(5.0f, 30.0f), pick(10) == 0,
                                static_cast<int>(pick(3) == 0 ? pick(6) : 0)};
                row.leaves.push_back(leaf);
                YGNodeRef node = make_leaf(leaf);
                YGNodeInsertChild(live.rows[r], node, live.leaves[r].size());
                live.leaves[r].push_back(node);
                break;
            }
            case 4:
                if (!row.leaves.empty()) {
                    row.leaves.pop_back();
                    YGNodeRemoveChild(live.rows[r], live.leaves[r].back());
                    YGNodeFree(live.leaves[r].back());
                    live.leaves[r].pop_back();
                }
                break;
            case 5:
                if (!row.leaves.empty()) {
                    const std::size_t l = pick(row.leaves.size());
                    row.leaves[l].height = size(5.0f, 40.0f);
                    YGNodeStyleSetHeight(live.leaves[r][l], row.leaves[l].height);
                }
                break;
            case 6:
                row.height = size(20.0f, 40.0f);
                if (row.mode != 2) {
                    YGNodeStyleSetHeight(live.rows[r], row.height);
                }
                break;
            case 7: {
                Row inserted = fixed_row(pick(3));
                inserted.mode = pick(4) == 0 ? 2 : 0;
                inserted.height = size(20.0f, 40.0f);
                YGNodeRef node = YGNodeNewWithConfig(config());
                style_row(node, inserted);
                std::vector<YGNodeRef> leaves;
                for (const Leaf& leaf : inserted.leaves) {
                    YGNodeRef l = make_leaf(leaf);
                    YGNodeInsertChild(node, l, leaves.size());
                    leaves.push_back(l);
                }
                inserted.wrapped = pick(2) == 0;
                YGNodeRef holder = hold(node, inserted.wrapped);
                YGNodeInsertChild(live.body, holder, r);
                spec.rows.insert(spec.rows.begin() + static_cast<std::ptrdiff_t>(r), inserted);
                live.holders.insert(live.holders.begin() + static_cast<std::ptrdiff_t>(r), holder);
                live.rows.insert(live.rows.begin() + static_cast<std::ptrdiff_t>(r), node);
                live.leaves.insert(live.leaves.begin() + static_cast<std::ptrdiff_t>(r),
                                   std::move(leaves));
                break;
            }
            case 8:
                if (spec.rows.size() > 3) {
                    YGNodeRemoveChild(live.body, live.holders[r]);
                    YGNodeFreeRecursive(live.holders[r]);
                    spec.rows.erase(spec.rows.begin() + static_cast<std::ptrdiff_t>(r));
                    live.holders.erase(live.holders.begin() + static_cast<std::ptrdiff_t>(r));
                    live.rows.erase(live.rows.begin() + static_cast<std::ptrdiff_t>(r));
                    live.leaves.erase(live.leaves.begin() + static_cast<std::ptrdiff_t>(r));
                }
                break;
            case 9:
                spec.width = pick(2) == 0 ? 300.0f : 360.0f;
                YGNodeStyleSetWidth(live.root, spec.width);
                break;
            case 10:
                if (!row.leaves.empty()) {
                    const std::size_t l = pick(row.leaves.size());
                    row.leaves[l].absolute = !row.leaves[l].absolute;
                    YGNodeStyleSetPositionType(live.leaves[r][l], row.leaves[l].absolute
                                                                      ? YGPositionTypeAbsolute
                                                                      : YGPositionTypeRelative);
                    const float left = row.leaves[l].absolute ? 3.0f : YGUndefined;
                    const float top = row.leaves[l].absolute ? 4.0f : YGUndefined;
                    YGNodeStyleSetPosition(live.leaves[r][l], YGEdgeLeft, left);
                    YGNodeStyleSetPosition(live.leaves[r][l], YGEdgeTop, top);
                }
                break;
            case 11:
            case 12:
                if (!row.leaves.empty()) {
                    // A kid of a nested container is touched: that container keeps its other kids.
                    YGNodeRef leaf = live.leaves[r][pick(row.leaves.size())];
                    if (YGNodeGetChildCount(leaf) > 0) {
                        touch_node(YGNodeGetChild(leaf, pick(YGNodeGetChildCount(leaf))));
                    }
                }
                break;
            default:
                break; // a pass with nothing dirty
            }
        }
        if (!matches_fresh(live, spec)) {
            tessera::testing::err() << "FAIL: fuzz seed " << seed << " step " << step
                                    << " differs from a fresh layout\n";
            ++failures;
            break;
        }
    }
    check(yg::cleanChildrenKeeps() > keeps, "the fuzz run kept some passes");
    free_live(live);
}

} // namespace yct

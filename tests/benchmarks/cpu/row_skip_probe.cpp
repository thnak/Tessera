// SPDX-License-Identifier: MIT
//
// Baseline probe for Campaign Loop P9 (audit R1/R2): does a row-direction container pay the full
// flex-loop cost when ONE fixed-size child is dirtied, while the equivalent column container
// (third_party/yoga patch 14, CleanChildren) skips it?
//
// Shape, both directions: a root holding N fixed-size items (60x20pt each) in a no-wrap flex
// container of fixed own size (columns: 300 wide, auto height; rows: 20000 wide, 40 high). After
// a cold full layout, ONE item is dirtied without changing anything (a filler leaf joins and
// leaves, exactly like the clean-children test fixture's touch()). The next layout then reports:
//   * node-layout visits (Yoga Event::NodeLayout, deterministic counter),
//   * hasNewLayout raises among the items (deterministic counter),
//   * patch-14 keeps (cleanChildrenKeeps()/cleanChildrenRelayouts() deltas, deterministic),
//   * median wall time over K dirty-layout rounds (trend only; Debug builds skip the timing).
// A column-direction control row runs the same measurement: patch 14 must keep it (~0 visits),
// so the probe self-validates the instrumentation before the row numbers mean anything. The
// probe exits nonzero if the column control does NOT keep, or if any post-dirty layout differs
// from a from-scratch layout (exact float equality, Yoga is deterministic).
//
// This is a measurement, not a gate: exit 77 in Debug builds (timings would be a different
// claim), matching cpu_benchmark. Usage: row_skip_probe [N] [ROUNDS]

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <unordered_map>
#include <vector>

#include <yoga/Yoga.h>
#include <yoga/algorithm/CleanChildren.h>
#include <yoga/event/event.h>

namespace {

std::unordered_map<const void*, int>& visits() {
    static std::unordered_map<const void*, int> value;
    return value;
}

YGConfigRef config() {
    static YGConfigRef value = [] {
        YGConfigRef c = YGConfigNew();
        YGConfigSetPointScaleFactor(c, 0.0f);
        return c;
    }();
    return value;
}

// One fixed-size item with two filler leaves.
YGNodeRef make_item() {
    YGNodeRef item = YGNodeNewWithConfig(config());
    YGNodeStyleSetWidth(item, 60.0f);
    YGNodeStyleSetHeight(item, 20.0f);
    YGNodeStyleSetFlexShrink(item, 0.0f);
    for (int i = 0; i < 2; ++i) {
        YGNodeRef leaf = YGNodeNewWithConfig(config());
        YGNodeStyleSetWidth(leaf, 10.0f);
        YGNodeStyleSetHeight(leaf, 8.0f);
        YGNodeInsertChild(item, leaf, i);
    }
    return item;
}

struct Scene {
    YGNodeRef root = nullptr;
    std::vector<YGNodeRef> items;
};

Scene build(bool rowDirection) {
    Scene scene;
    scene.root = YGNodeNewWithConfig(config());
    YGNodeStyleSetFlexDirection(scene.root,
                                rowDirection ? YGFlexDirectionRow : YGFlexDirectionColumn);
    YGNodeStyleSetFlexWrap(scene.root, YGWrapNoWrap);
    if (rowDirection) {
        YGNodeStyleSetWidth(scene.root, 20000.0f);
        YGNodeStyleSetHeight(scene.root, 40.0f);
    } else {
        YGNodeStyleSetWidth(scene.root, 300.0f);
    }
    // N is implicit in items size; caller appends.
    return scene;
}

void add_items(Scene& scene, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        YGNodeRef item = make_item();
        YGNodeInsertChild(scene.root, item, i);
        scene.items.push_back(item);
    }
}

void layout(const Scene& scene) {
    YGNodeCalculateLayout(scene.root, YGUndefined, YGUndefined, YGDirectionLTR);
}

// Dirties the item without changing anything about it: a leaf joins and leaves.
void touch(YGNodeRef item) {
    YGNodeRef leaf = YGNodeNewWithConfig(config());
    YGNodeStyleSetWidth(leaf, 5.0f);
    YGNodeStyleSetHeight(leaf, 5.0f);
    YGNodeInsertChild(item, leaf, YGNodeGetChildCount(item));
    YGNodeRemoveChild(item, leaf);
    YGNodeFree(leaf);
}

void clear_new_layout_rec(YGNodeRef node) {
    YGNodeSetHasNewLayout(node, false);
    YGNodeClearDescendantTouched(node);
    for (std::size_t i = 0; i < YGNodeGetChildCount(node); ++i) {
        clear_new_layout_rec(YGNodeGetChild(node, i));
    }
}

void clear_new_layout(const Scene& scene) {
    clear_new_layout_rec(scene.root);
}

int count_new_layout(const Scene& scene) {
    int count = 0;
    for (YGNodeRef item : scene.items) {
        count += YGNodeGetHasNewLayout(item) ? 1 : 0;
    }
    return count;
}

bool same_boxes(YGNodeRef a, YGNodeRef b) {
    if (YGNodeLayoutGetLeft(a) != YGNodeLayoutGetLeft(b) ||
        YGNodeLayoutGetTop(a) != YGNodeLayoutGetTop(b) ||
        YGNodeLayoutGetWidth(a) != YGNodeLayoutGetWidth(b) ||
        YGNodeLayoutGetHeight(a) != YGNodeLayoutGetHeight(b) ||
        YGNodeGetChildCount(a) != YGNodeGetChildCount(b)) {
        return false;
    }
    for (std::size_t i = 0; i < YGNodeGetChildCount(a); ++i) {
        if (!same_boxes(YGNodeGetChild(a, i), YGNodeGetChild(b, i))) {
            return false;
        }
    }
    return true;
}

struct Row {
    const char* label;
    std::size_t items = 0;
    int item_visits = 0;     // distinct items with >= 1 NodeLayout visit
    int total_visits = 0;    // sum of NodeLayout events over items
    int new_layout = 0;      // items raising hasNewLayout
    std::uint64_t keeps = 0; // patch-14 keeps during the measured layout
    std::uint64_t relayouts = 0;
    double median_us = 0.0;
    bool boxes_match = false;
};

Row measure(bool rowDirection, std::size_t count, int rounds, std::size_t touchIndex) {
    Row row;
    row.label = rowDirection ? "row   " : "column";
    row.items = count;

    Scene live = build(rowDirection);
    add_items(live, count);
    layout(live); // cold full pass: establishes patch-14 cached state

    Scene fresh = build(rowDirection);
    add_items(fresh, count);
    layout(fresh);

    std::vector<double> times_us;
    std::vector<double> per_round_us;
    for (int round = 0; round < rounds; ++round) {
        clear_new_layout(live);
        visits().clear();
        const std::uint64_t keeps0 = facebook::yoga::cleanChildrenKeeps();
        const std::uint64_t relayouts0 = facebook::yoga::cleanChildrenRelayouts();
        touch(live.items[touchIndex]);
        const auto t0 = std::chrono::steady_clock::now();
        layout(live);
        const auto t1 = std::chrono::steady_clock::now();
        per_round_us.push_back(std::chrono::duration<double, std::micro>(t1 - t0).count());
        if (round == 0) {
            row.keeps = facebook::yoga::cleanChildrenKeeps() - keeps0;
            row.relayouts = facebook::yoga::cleanChildrenRelayouts() - relayouts0;
            for (YGNodeRef item : live.items) {
                const auto found = visits().find(item);
                const int v = found == visits().end() ? 0 : found->second;
                row.item_visits += v > 0 ? 1 : 0;
                row.total_visits += v;
            }
            row.new_layout = count_new_layout(live);
        }
        // Exact-equality check every round (deterministic counters must also be stable).
        const bool match = same_boxes(live.root, fresh.root);
        row.boxes_match = match;
        if (!match) {
            std::fprintf(stderr, "FAIL: %s incremental layout differs from fresh (round %d)\n",
                         row.label, round);
        }
    }
    (void)times_us;
    std::sort(per_round_us.begin(), per_round_us.end());
    row.median_us = per_round_us.empty() ? 0.0 : per_round_us[per_round_us.size() / 2];
    YGNodeFreeRecursive(live.root);
    YGNodeFreeRecursive(fresh.root);
    return row;
}

} // namespace

int main(int argc, char** argv) {
#if defined(_DEBUG) || !defined(NDEBUG)
    std::puts("row_skip_probe: Release-only measurement (Debug skips, exit 77)");
    return 77;
#endif
    const std::size_t count = argc > 1 ? std::strtoul(argv[1], nullptr, 10) : 2000;
    const int rounds = argc > 2 ? std::atoi(argv[2]) : 21;

    facebook::yoga::Event::subscribe(
        [](YGNodeConstRef node, facebook::yoga::Event::Type type, facebook::yoga::Event::Data) {
            if (type == facebook::yoga::Event::NodeLayout) {
                ++visits()[node];
            }
        });

    std::printf("row_skip_probe: N=%zu items, %d rounds, one item dirtied per round\n", count,
                rounds);
    std::printf("%-8s %8s %10s %10s %10s %8s %9s %12s %8s\n", "dir", "items", "items_seen",
                "visits", "newLayout", "keeps", "relayouts", "median_us", "boxes_eq");

    const Row column = measure(false, count, rounds, count / 2);
    const Row rowdir = measure(true, count, rounds, count / 2);
    for (const Row& r : {column, rowdir}) {
        std::printf("%-8s %8zu %10d %10d %10d %8llu %9llu %12.1f %8s\n", r.label, r.items,
                    r.item_visits, r.total_visits, r.new_layout,
                    static_cast<unsigned long long>(r.keeps),
                    static_cast<unsigned long long>(r.relayouts), r.median_us,
                    r.boxes_match ? "yes" : "NO");
    }

    int failures = 0;
    // Control: the column container must have kept its pass (patch 14). If it does not, the
    // instrumentation or the tree shape is wrong and the row numbers are meaningless.
    if (column.keeps == 0) {
        std::fprintf(stderr,
                     "FAIL: column control did not keep (patch 14 inactive?) -- row numbers "
                     "are not interpretable\n");
        ++failures;
    }
    if (column.item_visits > 2) {
        std::fprintf(stderr, "FAIL: column control visited %d items (expected <= 2)\n",
                     column.item_visits);
        ++failures;
    }
    if (!column.boxes_match || !rowdir.boxes_match) {
        ++failures;
    }
    if (failures == 0) {
        std::puts("row_skip_probe: ok (column control keeps; row direction measured above)");
    }
    return failures == 0 ? 0 : 1;
}

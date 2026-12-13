// SPDX-License-Identifier: MIT
//
// Row-direction sibling of yoga_clean_children_fixture.hpp (third_party/yoga patch 17, the
// row-direction extension of patch 14's CleanChildren keep): a ROW body of fixed-size items
// mirrored by a plain spec, so the incrementally edited tree can be compared with one built
// from scratch. The item shape mirrors the column fixture splat transposed: items are fixed
// width and height (mode 1 of the column fixture), leaves fixed; modes cover the row hazards:
//   0: fixed width and height            1: auto width (content decides; must not keep)
//   2: fixed size with flex-grow         3: baseline aligned item (must not keep)
//   4: reference-baseline item (must not keep)
// Item leaves carry a baseline function in one fuzz case variant; the spec records its presence
// so the from-scratch tree matches.
//
// The layout uses one config with the point scale factor 0, as the engine does.

#pragma once

#include "tessera/testing/err_stream.hpp"

#include <algorithm>
#include <cstdint>
#include <random>
#include <unordered_map>
#include <vector>

#include <yoga/Yoga.h>
#include <yoga/algorithm/CleanChildren.h>
#include <yoga/event/event.h>

namespace yrt {

namespace yg = facebook::yoga;

inline int failures = 0;

inline void check(bool ok, const char* what) {
    if (!ok) {
        tessera::testing::err() << "FAIL: " << what << "\n";
        ++failures;
    }
}

inline YGConfigRef config() {
    static YGConfigRef value = [] {
        YGConfigRef c = YGConfigNew();
        YGConfigSetPointScaleFactor(c, 0.0f);
        return c;
    }();
    return value;
}

inline std::unordered_map<const void*, int>& visits() {
    static std::unordered_map<const void*, int> value;
    return value;
}

inline void count_visits() {
    yg::Event::subscribe([](YGNodeConstRef node, yg::Event::Type type, yg::Event::Data) {
        if (type == yg::Event::NodeLayout) {
            ++visits()[node];
        }
    });
}

// A fixed-size leaf. baseline_fn > 0: a baseline function returning that value (patch 17 gate).
struct Leaf {
    float width = 10.0f;
    float height = 10.0f;
    bool absolute = false;
    float baseline_fn = 0.0f;
};

struct Item {
    int mode = 0;
    float width = 80.0f;
    float height = 52.0f;
    float margin = 0.0f;
    bool wrapped = false; // inside a display:contents node, as a component is
    std::vector<Leaf> leaves;
};

struct Spec {
    float body_width = 4000.0f;
    float body_height = 300.0f;
    int body_wrap = 0;
    int body_align_items = 0; // 0 flex-start, 1 baseline, 2 stretch, 3 center
    float body_padding_percent = 0.0f;
    std::vector<Item> items;
};

struct Live {
    YGNodeRef root = nullptr;
    YGNodeRef body = nullptr;
    std::vector<YGNodeRef>
        holders; // what the body holds: the item, or its display:contents wrapper
    std::vector<YGNodeRef> items;
    std::vector<std::vector<YGNodeRef>> leaves;
};

inline float leaf_baseline(YGNodeConstRef /*node*/, float /*width*/, float height) {
    return height * 0.8f;
}

inline YGNodeRef make_leaf(const Leaf& leaf) {
    YGNodeRef node = YGNodeNewWithConfig(config());
    YGNodeStyleSetWidth(node, leaf.width);
    YGNodeStyleSetHeight(node, leaf.height);
    if (leaf.absolute) {
        YGNodeStyleSetPositionType(node, YGPositionTypeAbsolute);
        YGNodeStyleSetPosition(node, YGEdgeLeft, 3.0f);
        YGNodeStyleSetPosition(node, YGEdgeTop, 4.0f);
    }
    if (leaf.baseline_fn > 0.0f) {
        YGNodeSetBaselineFunc(node, leaf_baseline);
    }
    return node;
}

inline void style_item(YGNodeRef node, const Item& item) {
    YGNodeStyleSetFlexDirection(node, YGFlexDirectionColumn);
    YGNodeStyleSetFlexShrink(node, 0.0f);
    YGNodeStyleSetMargin(node, YGEdgeEnd, item.margin);
    switch (item.mode) {
    case 0:
        YGNodeStyleSetWidth(node, item.width);
        YGNodeStyleSetHeight(node, item.height);
        break;
    case 1:
        YGNodeStyleSetHeight(node, item.height);
        YGNodeStyleSetWidth(node, YGUndefined);
        break; // auto width: content decides
    case 2:
        YGNodeStyleSetWidth(node, item.width);
        YGNodeStyleSetHeight(node, item.height);
        YGNodeStyleSetFlexGrow(node, 1.0f);
        break;
    case 3:
        YGNodeStyleSetWidth(node, item.width);
        YGNodeStyleSetHeight(node, item.height);
        YGNodeStyleSetAlignSelf(node, YGAlignBaseline);
        break;
    case 4:
        YGNodeStyleSetWidth(node, item.width);
        YGNodeStyleSetHeight(node, item.height);
        YGNodeSetIsReferenceBaseline(node, true);
        break;
    default:
        break;
    }
}

inline void style_body(YGNodeRef body, const Spec& spec) {
    YGNodeStyleSetFlexDirection(body, YGFlexDirectionRow);
    YGNodeStyleSetFlexWrap(body, spec.body_wrap != 0 ? YGWrapWrap : YGWrapNoWrap);
    YGNodeStyleSetWidth(body, spec.body_width);
    YGNodeStyleSetHeight(body, spec.body_height);
    const YGAlign aligns[] = {YGAlignFlexStart, YGAlignBaseline, YGAlignStretch, YGAlignCenter};
    YGNodeStyleSetAlignItems(body, aligns[spec.body_align_items & 3]);
    if (spec.body_padding_percent > 0.0f) {
        YGNodeStyleSetPaddingPercent(body, YGEdgeLeft, spec.body_padding_percent);
    }
}

inline YGNodeRef hold(YGNodeRef item, bool wrapped) {
    if (!wrapped) {
        return item;
    }
    YGNodeRef wrapper = YGNodeNewWithConfig(config());
    YGNodeStyleSetDisplay(wrapper, YGDisplayContents);
    YGNodeInsertChild(wrapper, item, 0);
    return wrapper;
}

inline Live build(const Spec& spec) {
    Live live;
    live.root = YGNodeNewWithConfig(config());
    YGNodeStyleSetFlexDirection(live.root, YGFlexDirectionColumn);
    YGNodeStyleSetWidth(live.root, 5000.0f);
    live.body = YGNodeNewWithConfig(config());
    style_body(live.body, spec);
    YGNodeInsertChild(live.root, live.body, 0);
    for (std::size_t i = 0; i < spec.items.size(); ++i) {
        YGNodeRef item = YGNodeNewWithConfig(config());
        style_item(item, spec.items[i]);
        std::vector<YGNodeRef> leaves;
        for (const Leaf& leaf : spec.items[i].leaves) {
            YGNodeRef node = make_leaf(leaf);
            YGNodeInsertChild(item, node, leaves.size());
            leaves.push_back(node);
        }
        YGNodeRef holder = hold(item, spec.items[i].wrapped);
        YGNodeInsertChild(live.body, holder, i);
        live.holders.push_back(holder);
        live.items.push_back(item);
        live.leaves.push_back(std::move(leaves));
    }
    return live;
}

inline void layout(const Live& live) {
    YGNodeCalculateLayout(live.root, YGUndefined, YGUndefined, YGDirectionLTR);
}

inline bool same_tree(YGNodeRef a, YGNodeRef b) {
    if (YGNodeLayoutGetLeft(a) != YGNodeLayoutGetLeft(b) ||
        YGNodeLayoutGetTop(a) != YGNodeLayoutGetTop(b) ||
        YGNodeLayoutGetWidth(a) != YGNodeLayoutGetWidth(b) ||
        YGNodeLayoutGetHeight(a) != YGNodeLayoutGetHeight(b) ||
        YGNodeGetChildCount(a) != YGNodeGetChildCount(b)) {
        return false;
    }
    for (std::size_t i = 0; i < YGNodeGetChildCount(a); ++i) {
        if (!same_tree(YGNodeGetChild(a, i), YGNodeGetChild(b, i))) {
            return false;
        }
    }
    return true;
}

// The incrementally maintained tree against one built from the spec: the full algorithm.
inline bool matches_fresh(const Live& live, const Spec& spec) {
    layout(live);
    Live fresh = build(spec);
    layout(fresh);
    const bool same = same_tree(live.root, fresh.root);
    YGNodeFreeRecursive(fresh.root);
    return same;
}

inline void free_live(Live& live) {
    YGNodeFreeRecursive(live.root);
    live.root = nullptr;
}

inline Item fixed_item(std::size_t leaves) {
    Item item;
    for (std::size_t i = 0; i < leaves; ++i) {
        item.leaves.push_back(Leaf{20.0f + static_cast<float>(i) * 5.0f, 12.0f, false, 0.0f});
    }
    return item;
}

inline Spec bar(std::size_t items, std::size_t leaves = 2, bool wrapped = false) {
    Spec spec;
    for (std::size_t i = 0; i < items; ++i) {
        spec.items.push_back(fixed_item(leaves));
        spec.items.back().wrapped = wrapped;
    }
    return spec;
}

// Dirties the item without changing anything about it: a leaf joins and leaves.
inline void touch_node(YGNodeRef node) {
    YGNodeRef leaf = make_leaf(Leaf{});
    YGNodeInsertChild(node, leaf, YGNodeGetChildCount(node));
    YGNodeRemoveChild(node, leaf);
    YGNodeFree(leaf);
}

inline void touch(Live& live, std::size_t index) {
    touch_node(live.items[index]);
}

inline int visited(YGNodeConstRef node) {
    const auto found = visits().find(node);
    return found == visits().end() ? 0 : found->second;
}

// True when the pass walked every item, which is what the full algorithm does.
inline bool all_items_visited(const Live& live) {
    return std::all_of(live.items.begin(), live.items.end(),
                       [](YGNodeRef item) { return visited(item) > 0; });
}

inline void clear_new_layout(YGNodeRef node) {
    YGNodeSetHasNewLayout(node, false);
    YGNodeClearDescendantTouched(node);
    for (std::size_t i = 0; i < YGNodeGetChildCount(node); ++i) {
        clear_new_layout(YGNodeGetChild(node, i));
    }
}

// The randomized edit sequence (yoga_clean_children_row_fuzz.cpp).
void fuzz(unsigned seed, std::size_t steps);

} // namespace yrt

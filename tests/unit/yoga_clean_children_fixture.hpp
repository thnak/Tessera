// SPDX-License-Identifier: MIT
//
// Shared fixture of the Yoga clean-children tests (third_party/yoga patch 14): a column body of
// rows (optionally inside display:contents wrappers, as components are) mirrored by a plain spec,
// so the incrementally edited tree can be compared with one built from scratch.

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

namespace yct {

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

struct Leaf {
    float width = 10.0f;
    float height = 10.0f;
    bool absolute = false;
    int kids = 0; // > 0: a column of that many fixed-height children (a nested container)
};

// mode 0: fixed height, stretched width; 1: fixed width and height; 2: auto height (content);
// 3: fixed height with flex-grow in the body's main axis.
struct Row {
    int mode = 0;
    float height = 52.0f;
    float width = 80.0f;
    float margin = 0.0f;
    bool wrapped = false; // inside a display:contents node, as a component is
    std::vector<Leaf> leaves;
};

struct Spec {
    float width = 300.0f;
    float body_height = -1.0f; // < 0: auto
    int body_wrap = 0;
    float body_padding_percent = 0.0f;
    std::vector<Row> rows;
};

struct Live {
    YGNodeRef root = nullptr;
    YGNodeRef body = nullptr;
    std::vector<YGNodeRef> holders; // what the body holds: the row, or its display:contents wrapper
    std::vector<YGNodeRef> rows;
    std::vector<std::vector<YGNodeRef>> leaves;
};

inline YGNodeRef make_leaf(const Leaf& leaf) {
    YGNodeRef node = YGNodeNewWithConfig(config());
    YGNodeStyleSetWidth(node, leaf.width);
    YGNodeStyleSetHeight(node, leaf.height);
    if (leaf.absolute) {
        YGNodeStyleSetPositionType(node, YGPositionTypeAbsolute);
        YGNodeStyleSetPosition(node, YGEdgeLeft, 3.0f);
        YGNodeStyleSetPosition(node, YGEdgeTop, 4.0f);
    }
    for (int k = 0; k < leaf.kids; ++k) {
        YGNodeRef kid = YGNodeNewWithConfig(config());
        YGNodeStyleSetHeight(kid, 4.0f + static_cast<float>(k % 3));
        YGNodeInsertChild(node, kid, static_cast<std::size_t>(k));
    }
    return node;
}

inline void style_row(YGNodeRef node, const Row& row) {
    YGNodeStyleSetFlexDirection(node, YGFlexDirectionRow);
    YGNodeStyleSetFlexShrink(node, 0.0f);
    YGNodeStyleSetMargin(node, YGEdgeBottom, row.margin);
    switch (row.mode) {
    case 0:
        YGNodeStyleSetHeight(node, row.height);
        break;
    case 1:
        YGNodeStyleSetHeight(node, row.height);
        YGNodeStyleSetWidth(node, row.width);
        break;
    case 3:
        YGNodeStyleSetHeight(node, row.height);
        YGNodeStyleSetFlexGrow(node, 1.0f);
        break;
    default:
        break;
    }
}

inline void style_body(YGNodeRef body, const Spec& spec) {
    YGNodeStyleSetFlexDirection(body, YGFlexDirectionColumn);
    YGNodeStyleSetFlexWrap(body, spec.body_wrap != 0 ? YGWrapWrap : YGWrapNoWrap);
    if (spec.body_height >= 0.0f) {
        YGNodeStyleSetHeight(body, spec.body_height);
    }
    if (spec.body_padding_percent > 0.0f) {
        YGNodeStyleSetPaddingPercent(body, YGEdgeLeft, spec.body_padding_percent);
    }
}

inline YGNodeRef hold(YGNodeRef row, bool wrapped) {
    if (!wrapped) {
        return row;
    }
    YGNodeRef wrapper = YGNodeNewWithConfig(config());
    YGNodeStyleSetDisplay(wrapper, YGDisplayContents);
    YGNodeInsertChild(wrapper, row, 0);
    return wrapper;
}

inline Live build(const Spec& spec) {
    Live live;
    live.root = YGNodeNewWithConfig(config());
    YGNodeStyleSetFlexDirection(live.root, YGFlexDirectionColumn);
    YGNodeStyleSetWidth(live.root, spec.width);
    live.body = YGNodeNewWithConfig(config());
    style_body(live.body, spec);
    YGNodeInsertChild(live.root, live.body, 0);
    for (std::size_t i = 0; i < spec.rows.size(); ++i) {
        YGNodeRef row = YGNodeNewWithConfig(config());
        style_row(row, spec.rows[i]);
        std::vector<YGNodeRef> leaves;
        for (const Leaf& leaf : spec.rows[i].leaves) {
            YGNodeRef node = make_leaf(leaf);
            YGNodeInsertChild(row, node, leaves.size());
            leaves.push_back(node);
        }
        YGNodeRef holder = hold(row, spec.rows[i].wrapped);
        YGNodeInsertChild(live.body, holder, i);
        live.holders.push_back(holder);
        live.rows.push_back(row);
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

inline Row fixed_row(std::size_t leaves) {
    Row row;
    for (std::size_t i = 0; i < leaves; ++i) {
        row.leaves.push_back(Leaf{20.0f + static_cast<float>(i) * 5.0f, 12.0f, false});
    }
    return row;
}

inline Spec table(std::size_t rows, std::size_t leaves = 2, bool wrapped = false) {
    Spec spec;
    for (std::size_t i = 0; i < rows; ++i) {
        spec.rows.push_back(fixed_row(leaves));
        spec.rows.back().wrapped = wrapped;
    }
    return spec;
}

// Dirties the row without changing what it is: a leaf joins and leaves.
inline void touch_node(YGNodeRef node) {
    YGNodeRef leaf = make_leaf(Leaf{});
    YGNodeInsertChild(node, leaf, YGNodeGetChildCount(node));
    YGNodeRemoveChild(node, leaf);
    YGNodeFree(leaf);
}

inline void touch(Live& live, std::size_t index) {
    touch_node(live.rows[index]);
}

inline int visited(YGNodeConstRef node) {
    const auto found = visits().find(node);
    return found == visits().end() ? 0 : found->second;
}

// True when the pass walked every row, which is what the full algorithm does.
inline bool all_rows_visited(const Live& live) {
    return std::all_of(live.rows.begin(), live.rows.end(),
                       [](YGNodeRef row) { return visited(row) > 0; });
}

inline void clear_new_layout(YGNodeRef node) {
    YGNodeSetHasNewLayout(node, false);
    YGNodeClearDescendantTouched(node);
    for (std::size_t i = 0; i < YGNodeGetChildCount(node); ++i) {
        clear_new_layout(YGNodeGetChild(node, i));
    }
}

// The randomized edit sequence (yoga_clean_children_fuzz.cpp).
void fuzz(unsigned seed, std::size_t steps);

} // namespace yct

// SPDX-License-Identifier: MIT
//
// The display:contents count of a Yoga node (third_party/yoga patch 13): a parent with no
// display:contents child skips reading each child's display, which is only sound while the count
// is exact. It used to be adjusted when a child was inserted or removed and not when an attached
// child's display changed, so a style rebuilt in place left it stale. This builds the same tree
// two ways, one with display:contents set before the insert (the path that was always right) and
// one with it flipped on an attached child, and requires the same boxes both ways and after the
// flip back.

#include "tessera/testing/err_stream.hpp"

#include <cmath>
#include <vector>

#include <yoga/Yoga.h>

namespace {

struct Tree {
    YGNodeRef root = nullptr;
    YGNodeRef middle = nullptr;
    std::vector<YGNodeRef> leaves;
};

YGNodeRef fixed(float width, float height) {
    YGNodeRef node = YGNodeNew();
    YGNodeStyleSetWidth(node, width);
    YGNodeStyleSetHeight(node, height);
    return node;
}

// root -> [a, middle -> [x, y], b]; `contents_first` sets middle's display before it is attached.
Tree build(bool contents_first) {
    Tree tree;
    tree.root = fixed(300.0f, 50.0f);
    YGNodeStyleSetFlexDirection(tree.root, YGFlexDirectionRow);
    YGNodeRef a = fixed(50.0f, 50.0f);
    tree.middle = fixed(10.0f, 10.0f);
    YGNodeRef x = fixed(20.0f, 50.0f);
    YGNodeRef y = fixed(30.0f, 50.0f);
    YGNodeRef b = fixed(50.0f, 50.0f);
    YGNodeInsertChild(tree.middle, x, 0);
    YGNodeInsertChild(tree.middle, y, 1);
    if (contents_first) {
        YGNodeStyleSetDisplay(tree.middle, YGDisplayContents);
    }
    YGNodeInsertChild(tree.root, a, 0);
    YGNodeInsertChild(tree.root, tree.middle, 1);
    YGNodeInsertChild(tree.root, b, 2);
    tree.leaves = {a, x, y, b};
    return tree;
}

bool same_boxes(const Tree& left, const Tree& right) {
    YGNodeCalculateLayout(left.root, 300.0f, 50.0f, YGDirectionLTR);
    YGNodeCalculateLayout(right.root, 300.0f, 50.0f, YGDirectionLTR);
    for (std::size_t i = 0; i < left.leaves.size(); ++i) {
        const YGNodeRef l = left.leaves[i];
        const YGNodeRef r = right.leaves[i];
        // A leaf under the contents node is positioned relative to the root, so compare the
        // offsets from the leaf's own parent chain through the layout the root computed.
        if (std::fabs(YGNodeLayoutGetLeft(l) - YGNodeLayoutGetLeft(r)) > 0.01f ||
            std::fabs(YGNodeLayoutGetWidth(l) - YGNodeLayoutGetWidth(r)) > 0.01f) {
            return false;
        }
    }
    return true;
}

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "yoga_contents_count: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    bool ok = true;

    Tree reference = build(true);
    Tree flipped = build(false);
    // The flat tree: the contents node's children take its place among the root's.
    YGNodeStyleSetDisplay(flipped.middle, YGDisplayContents);
    ok = expect(same_boxes(flipped, reference),
                "contents set on an attached child lays out the same") &&
         ok;
    // The two leaves under the contents node sit next to a and b, in a row.
    ok = expect(std::fabs(YGNodeLayoutGetLeft(flipped.leaves[1]) - 50.0f) < 0.01f &&
                    std::fabs(YGNodeLayoutGetLeft(flipped.leaves[3]) - 100.0f) < 0.01f,
                "the contents node's children are flex items of the root") &&
         ok;

    // Back to a flex item, in place: the middle node is a box again and its children sit inside it.
    YGNodeStyleSetDisplay(flipped.middle, YGDisplayFlex);
    Tree plain = build(false);
    ok = expect(same_boxes(flipped, plain),
                "contents cleared on an attached child lays out the same") &&
         ok;

    // The style copy path (a retained node's style is rebuilt from a pristine copy).
    YGNodeRef pristine = YGNodeNew();
    YGNodeStyleSetDisplay(pristine, YGDisplayContents);
    YGNodeCopyStyle(plain.middle, pristine);
    YGNodeStyleSetWidth(plain.middle, 10.0f);
    YGNodeStyleSetHeight(plain.middle, 10.0f);
    Tree again = build(true);
    ok = expect(same_boxes(plain, again), "contents through a style copy lays out the same") && ok;
    YGNodeFree(pristine);

    YGNodeFreeRecursive(reference.root);
    YGNodeFreeRecursive(flipped.root);
    YGNodeFreeRecursive(plain.root);
    YGNodeFreeRecursive(again.root);
    if (ok) {
        tessera::testing::out() << "yoga_contents_count: ok\n";
    }
    return ok ? 0 : 1;
}

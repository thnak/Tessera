// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/apply_layout.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <memory>
#include <vector>

namespace {

using tessera::ui::Dirty;
using tessera::ui::Node;
using tessera::ui::layout::LayoutApplyResult;
using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutInsets;
using tessera::ui::layout::LayoutResult;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "layout_apply: " << message << "\n";
    }
    return condition;
}

bool near(float lhs, float rhs) {
    return std::abs(lhs - rhs) <= 0.01f;
}

bool rect_is(const Node& node, float x, float y, float width, float height) {
    const auto& bounds = node.bounds();
    return near(bounds.x, x) && near(bounds.y, y) && near(bounds.width, width) &&
           near(bounds.height, height);
}

bool any_paint_dirty(const Node& node) {
    return tessera::ui::has_any(node.dirty(), Dirty::Paint | Dirty::Render);
}

} // namespace

int main() {
    Node root(1);
    auto panel = std::make_unique<Node>(2);
    Node& panel_ref = root.add_child(std::move(panel));
    auto label = std::make_unique<Node>(3);
    Node& label_ref = panel_ref.add_child(std::move(label));

    root.clear_dirty(Dirty::All);
    panel_ref.clear_dirty(Dirty::All);
    label_ref.clear_dirty(Dirty::All);

    // The panel's border box is inset by 5 left/right and 10 top/bottom of padding+border, so its
    // used content box is 190x80 (issue #1313: the apply step exposes it for size interpolation).
    const LayoutResult layout{{LayoutBox{1, {0.0f, 0.0f, 400.0f, 300.0f}},
                               LayoutBox{2, {10.0f, 20.0f, 200.0f, 100.0f},
                                         LayoutInsets{5.0f, 10.0f, 5.0f, 10.0f}},
                               LayoutBox{3, {15.0f, 27.0f, 50.0f, 10.0f}}}};
    const LayoutApplyResult applied = tessera::ui::layout::apply_layout(layout, root);
    if (!expect(applied.applied == 3, "applied count") ||
        !expect(applied.missing == 0, "missing count") ||
        !expect(applied.extra == 0, "extra count") ||
        !expect(rect_is(root, 0, 0, 400, 300), "root bounds") ||
        !expect(rect_is(panel_ref, 10, 20, 200, 100), "child local bounds") ||
        !expect(rect_is(label_ref, 5, 7, 50, 10), "grandchild local bounds")) {
        return 1;
    }
    // The used content-box size is the border box inset by padding and border (issue #1313). A
    // box with no insets reports its border box; the panel reports 190x80.
    if (!expect(near(root.used_content_width(), 400.0f) &&
                    near(root.used_content_height(), 300.0f),
                "root used content size") ||
        !expect(near(panel_ref.used_content_width(), 190.0f) &&
                    near(panel_ref.used_content_height(), 80.0f),
                "panel used content size") ||
        !expect(near(label_ref.used_content_width(), 50.0f) &&
                    near(label_ref.used_content_height(), 10.0f),
                "grandchild used content size")) {
        return 7;
    }

    // Parent-relative bounds must still compose into absolute world geometry (the contract that
    // damage and paint consume).
    const auto panel_world = panel_ref.world_bounds();
    const auto label_world = label_ref.world_bounds();
    if (!expect(near(panel_world.x, 10.0f) && near(panel_world.y, 20.0f), "panel world origin") ||
        !expect(near(label_world.x, 15.0f) && near(label_world.y, 27.0f),
                "grandchild world origin") ||
        !expect(root.hit_test_deep(20.0f, 30.0f) == &label_ref, "nested hit after layout") ||
        !expect(root.hit_test_deep(20.0f, 20.0f) == &panel_ref, "parent hit after layout")) {
        return 6;
    }

    if (!expect(any_paint_dirty(panel_ref), "child paint dirty") ||
        !expect(any_paint_dirty(label_ref), "grandchild paint dirty") ||
        !expect(tessera::ui::has_any(root.subtree_dirty(), Dirty::Paint | Dirty::Render),
                "root subtree dirty")) {
        return 2;
    }

    root.clear_dirty(Dirty::All);
    panel_ref.clear_dirty(Dirty::All);
    label_ref.clear_dirty(Dirty::All);
    const LayoutApplyResult repeated = tessera::ui::layout::apply_layout(layout, root);
    if (!expect(repeated.applied == 3, "repeat applied") ||
        !expect(root.dirty() == Dirty::Clean, "same root bounds stay clean") ||
        !expect(panel_ref.dirty() == Dirty::Clean, "same child bounds stay clean") ||
        !expect(label_ref.dirty() == Dirty::Clean, "same grandchild bounds stay clean")) {
        return 3;
    }

    const LayoutResult partial{
        {{LayoutBox{1, {0.0f, 0.0f, 400.0f, 300.0f}}, LayoutBox{2, {10.0f, 20.0f, 200.0f, 100.0f}},
          LayoutBox{4, {0.0f, 0.0f, 5.0f, 5.0f}}}}};
    const LayoutApplyResult mismatched = tessera::ui::layout::apply_layout(partial, root);
    if (!expect(mismatched.applied == 2, "partial applied") ||
        !expect(mismatched.missing == 1, "partial missing subtree") ||
        !expect(mismatched.extra == 1, "partial extra box")) {
        return 4;
    }

    const LayoutResult missing_root{{{LayoutBox{2, {10.0f, 20.0f, 200.0f, 100.0f}},
                                      LayoutBox{3, {15.0f, 27.0f, 50.0f, 10.0f}}}}};
    const LayoutApplyResult missing = tessera::ui::layout::apply_layout(missing_root, root);
    if (!expect(missing.applied == 0, "missing root applies nothing") ||
        !expect(missing.missing == 3, "missing root counts tree") ||
        !expect(missing.extra == 2, "missing root extra boxes")) {
        return 5;
    }

    // The result's boxes are in layout order, which a CSS `order` permutation can make differ from
    // the scene's tree order (issue #735, slice H). The lookup must not depend on that order: the
    // same boxes in reverse still resolve every node, and the counts stay the same.
    const LayoutResult reversed{{LayoutBox{3, {15.0f, 27.0f, 50.0f, 10.0f}},
                                 LayoutBox{2, {10.0f, 20.0f, 200.0f, 100.0f}},
                                 LayoutBox{1, {0.0f, 0.0f, 400.0f, 300.0f}}}};
    const LayoutApplyResult reordered = tessera::ui::layout::apply_layout(reversed, root);
    if (!expect(reordered.applied == 3, "reordered applied") ||
        !expect(reordered.missing == 0, "reordered missing") ||
        !expect(reordered.extra == 0, "reordered extra") ||
        !expect(rect_is(root, 0, 0, 400, 300), "reordered root bounds") ||
        !expect(rect_is(panel_ref, 10, 20, 200, 100), "reordered child local bounds") ||
        !expect(rect_is(label_ref, 5, 7, 50, 10), "reordered grandchild local bounds")) {
        return 7;
    }

    // A duplicate id keeps the last box, like the map this replaced, and counts as one matched id:
    // the second box is `extra`, not a second application.
    const LayoutResult duplicated{
        {LayoutBox{1, {0.0f, 0.0f, 400.0f, 300.0f}}, LayoutBox{2, {10.0f, 20.0f, 200.0f, 100.0f}},
         LayoutBox{2, {30.0f, 40.0f, 60.0f, 70.0f}}, LayoutBox{3, {15.0f, 27.0f, 50.0f, 10.0f}}}};
    const LayoutApplyResult twice = tessera::ui::layout::apply_layout(duplicated, root);
    if (!expect(twice.applied == 3, "duplicate id applies the node once") ||
        !expect(twice.missing == 0, "duplicate id leaves nothing missing") ||
        !expect(twice.extra == 1, "duplicate id counts the second box extra") ||
        !expect(rect_is(panel_ref, 30, 40, 60, 70), "duplicate id keeps the last box")) {
        return 8;
    }

    // The resized list: a pure move is not a size change, a size change lists the topmost node
    // only (its descendants are covered by the subtree walk), and the vector is cleared per call.
    std::vector<const Node*> resized{&root};
    const LayoutResult moved{{LayoutBox{1, {0.0f, 0.0f, 400.0f, 300.0f}},
                              LayoutBox{2, {50.0f, 60.0f, 60.0f, 70.0f}},
                              LayoutBox{3, {55.0f, 67.0f, 50.0f, 10.0f}}}};
    (void)tessera::ui::layout::apply_layout(moved, root, resized);
    if (!expect(resized.empty(), "a move without a size change lists nothing")) {
        return 9;
    }
    const LayoutResult grown{{LayoutBox{1, {0.0f, 0.0f, 400.0f, 300.0f}},
                              LayoutBox{2, {50.0f, 60.0f, 90.0f, 70.0f}},
                              LayoutBox{3, {55.0f, 67.0f, 80.0f, 10.0f}}}};
    (void)tessera::ui::layout::apply_layout(grown, root, resized);
    if (!expect(resized.size() == 1 && resized[0] == &panel_ref,
                "only the topmost resized node is listed")) {
        return 10;
    }
    const LayoutResult leaf_only{{LayoutBox{1, {0.0f, 0.0f, 400.0f, 300.0f}},
                                  LayoutBox{2, {50.0f, 60.0f, 90.0f, 70.0f}},
                                  LayoutBox{3, {55.0f, 67.0f, 20.0f, 10.0f}}}};
    (void)tessera::ui::layout::apply_layout(leaf_only, root, resized);
    if (!expect(resized.size() == 1 && resized[0] == &label_ref, "a resized leaf is listed")) {
        return 11;
    }

    // Layout-produced scroll content: the extent of the children, in the scroller's content space;
    // a virtual container keeps the size its owner set.
    {
        Node host(1);
        Node& scroller = host.add_child(std::make_unique<Node>(2));
        scroller.set_element_kind("Scroll");
        scroller.set_scrollable_y(true);
        scroller.add_child(std::make_unique<Node>(3));
        scroller.add_child(std::make_unique<Node>(4));
        Node& owned = host.add_child(std::make_unique<Node>(5));
        owned.set_element_kind("VirtualList");
        owned.set_scrollable_y(true);
        owned.set_content_size(100.0f, 777.0f);
        const LayoutResult tall{{LayoutBox{1, {0.0f, 0.0f, 400.0f, 300.0f}},
                                 LayoutBox{2, {0.0f, 0.0f, 400.0f, 200.0f}},
                                 LayoutBox{3, {0.0f, 0.0f, 400.0f, 500.0f}},
                                 LayoutBox{4, {0.0f, 510.0f, 400.0f, 90.0f}},
                                 LayoutBox{5, {0.0f, 200.0f, 400.0f, 100.0f}}}};
        (void)tessera::ui::layout::apply_layout(tall, host);
        if (!expect(near(scroller.content_height(), 600.0f),
                    "a scroller's content is its children's extent") ||
            !expect(near(owned.content_height(), 777.0f),
                    "a virtual container keeps its owner's size")) {
            return 12;
        }
        (void)scroller.set_scroll_offset(0.0f, 1000.0f);
        if (!expect(near(scroller.scroll_y(), 400.0f), "the offset clamps to content - viewport")) {
            return 13;
        }
    }

    tessera::testing::out() << "layout_apply: ok\n";
    return 0;
}

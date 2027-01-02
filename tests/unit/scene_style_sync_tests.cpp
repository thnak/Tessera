// SPDX-License-Identifier: MIT
//
// Style -> scene sync: z-index, transform and box-shadow reach are copied from computed style onto
// nodes, only dirty what changed, skip invisible subtrees, and drive hit testing and damage.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/damage_pass.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/scene_style_sync.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <map>
#include <memory>
#include <utility>

namespace {

using tessera::ui::Dirty;
using tessera::ui::has_flag;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::paint::StyleProvider;
using tessera::ui::paint::sync_scene_style;
using tessera::ui::style::ComputedStyle;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scene_style_sync: " << message << "\n";
    }
    return condition;
}

ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle style;
    for (const auto& [property, value] : values) {
        style.set(property, value);
    }
    return style;
}

class StubStyles final : public StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

bool near(float a, float b) {
    return std::abs(a - b) < 0.01f;
}

constexpr Dirty kVisual = Dirty::Paint | Dirty::Render;

bool z_index_values() {
    Node root(1);
    root.set_bounds({0, 0, 100, 100});
    Node& a = root.add_child(std::make_unique<Node>(2));
    Node& b = root.add_child(std::make_unique<Node>(3));
    Node& c = root.add_child(std::make_unique<Node>(4));
    Node& d = root.add_child(std::make_unique<Node>(5));
    StubStyles styles;
    styles.set(2, styled({{"z-index", "5"}}));
    styles.set(3, styled({{"z-index", "auto"}}));
    styles.set(4, styled({{"z-index", "-2"}}));
    styles.set(5, styled({{"z-index", "abc"}}));
    const auto result = sync_scene_style(root, styles);
    return expect(a.z_index() == 5 && b.z_index() == 0 && c.z_index() == -2 && d.z_index() == 0,
                  "z-index integers apply; auto and invalid values are 0") &&
           expect(result.nodes == 5 && result.changed_z_index == 2, "two nodes changed");
}

// A component host (`display: contents`) has no box, so the `z-index` of the element it renders
// ranks against the host's siblings, as it does in a browser where the host does not exist.
bool z_index_passes_component_hosts() {
    Node root(1);
    root.set_bounds({0, 0, 100, 100});
    Node& host = root.add_child(std::make_unique<Node>(2));
    Node& inner = host.add_child(std::make_unique<Node>(3));
    Node& card = inner.add_child(std::make_unique<Node>(4));
    Node& sibling = root.add_child(std::make_unique<Node>(5));
    Node& pair = root.add_child(std::make_unique<Node>(6));
    pair.add_child(std::make_unique<Node>(7));
    pair.add_child(std::make_unique<Node>(8));
    for (Node* node : {&host, &inner, &card, &sibling}) {
        node->set_bounds({0, 0, 50, 50});
    }
    StubStyles styles;
    styles.set(2, styled({{"display", "contents"}}));
    styles.set(3, styled({{"display", "contents"}}));
    styles.set(4, styled({{"z-index", "5"}}));
    styles.set(5, styled({{"z-index", "2"}}));
    styles.set(6, styled({{"display", "contents"}}));
    styles.set(7, styled({{"z-index", "3"}}));
    styles.set(8, styled({{"z-index", "-1"}}));
    sync_scene_style(root, styles);
    bool ok = expect(host.z_index() == 5 && inner.z_index() == 5,
                     "nested hosts take the root's z-index") &&
              expect(sibling.z_index() == 2 && pair.z_index() == 0,
                     "siblings keep theirs; a host of differing levels stays at auto") &&
              expect(root.hit_test_deep(10, 10) == &card, "the raised card is on top");

    // A steady scene changes nothing, and a lowered root lowers the host again.
    const auto again = sync_scene_style(root, styles);
    ok = expect(again.changed_z_index == 0, "a second sync changes nothing") && ok;
    styles.set(4, styled({{"z-index", "-2"}}));
    sync_scene_style(root, styles);
    ok = expect(host.z_index() == -2, "a negative level passes too") && ok;
    // A scoped restyle of the element alone refolds the hosts above it.
    styles.set(4, styled({}));
    const Node* const dirty[] = {&card};
    tessera::ui::paint::sync_scene_style_scoped(styles, dirty);
    return expect(host.z_index() == 0 && inner.z_index() == 0, "a scoped sync clears the hosts") &&
           ok;
}

bool transform_drives_bounds_and_hit_testing() {
    Node root(1);
    root.set_bounds({0, 0, 400, 400});
    Node& box = root.add_child(std::make_unique<Node>(2));
    box.set_bounds({10, 10, 100, 50});
    Node& child = box.add_child(std::make_unique<Node>(3));
    child.set_bounds({0, 0, 20, 20});
    StubStyles styles;
    styles.set(2, styled({{"transform", "translate(20px, 0)"}}));
    sync_scene_style(root, styles);
    bool ok = expect(near(box.world_bounds().x, 30) && near(box.world_bounds().width, 100),
                     "translate moves the box") &&
              expect(box.hit_test(35, 20) && !box.hit_test(15, 20),
                     "hit testing follows the transform") &&
              expect(near(child.world_bounds().x, 30), "children move with their parent");

    styles.set(2, styled({{"transform", "scale(2)"}}));
    sync_scene_style(root, styles);
    // Scale about the center (60, 35): the 100x50 box becomes 200x100 starting at (-40, -15).
    ok = expect(near(box.world_bounds().x, -40) && near(box.world_bounds().y, -15) &&
                    near(box.world_bounds().width, 200) && near(box.world_bounds().height, 100),
                "scale grows the box about the center") &&
         expect(near(child.world_bounds().width, 40), "children scale with their parent") && ok;

    styles.set(2, styled({{"transform", "scale(2)"}, {"transform-origin", "left top"}}));
    sync_scene_style(root, styles);
    ok = expect(near(box.world_bounds().x, 10) && near(box.world_bounds().y, 10) &&
                    near(box.world_bounds().width, 200),
                "transform-origin anchors the scale at the corner") &&
         ok;

    styles.set(2, styled({{"transform", "rotate(90deg)"}}));
    sync_scene_style(root, styles);
    // A quarter turn about the center swaps width and height (100x50 -> 50x100) around (60, 35).
    ok = expect(near(box.world_bounds().width, 50) && near(box.world_bounds().height, 100),
                "a 90 degree rotation swaps the box extents") &&
         ok;

    styles.set(2, styled({{"transform", "bogus(1)"}}));
    sync_scene_style(root, styles);
    ok = expect(near(box.world_bounds().width, 100) && near(box.world_bounds().x, 10),
                "an invalid transform leaves the node untransformed") &&
         ok;

    // The individual properties (issue #1308) alone, then composed with the list: translate is
    // applied outside the scale, so the 20 px move is not doubled.
    styles.set(2, styled({{"translate", "20px 0"}}));
    sync_scene_style(root, styles);
    ok = expect(near(box.world_bounds().x, 30) && near(box.world_bounds().width, 100),
                "the translate property moves the box") &&
         ok;
    styles.set(2, styled({{"translate", "20px 0"}, {"scale", "2"}, {"transform", "none"}}));
    sync_scene_style(root, styles);
    ok = expect(near(box.world_bounds().width, 200) && near(box.world_bounds().x, -20),
                "translate and scale properties compose about the center") &&
         ok;
    styles.set(2, styled({{"rotate", "90deg"}}));
    sync_scene_style(root, styles);
    return expect(near(box.world_bounds().width, 50) && near(box.world_bounds().height, 100),
                  "the rotate property turns the box") &&
           ok;
}

bool shadow_outsets_reach_damage() {
    Node root(1);
    root.set_bounds({0, 0, 400, 400});
    Node& box = root.add_child(std::make_unique<Node>(2));
    box.set_bounds({50, 50, 100, 40});
    StubStyles styles;
    styles.set(2, styled({{"box-shadow", "6px 4px 10px 2px #000000"}}));
    const auto result = sync_scene_style(root, styles);
    const auto damage = tessera::ui::layout::node_damage_rect(box);
    // reach = spread 2 + blur 10 = 12: left 12-6, right 12+6, top 12-4, bottom 12+4.
    return expect(result.changed_outsets == 1, "the node picked up shadow outsets") &&
           expect(near(box.paint_outsets().left, 6) && near(box.paint_outsets().right, 18) &&
                      near(box.paint_outsets().top, 8) && near(box.paint_outsets().bottom, 16),
                  "outsets match offset, spread and blur") &&
           expect(near(damage.x, 44) && near(damage.y, 42) && near(damage.width, 124) &&
                      near(damage.height, 64),
                  "damage covers the shadow") &&
           expect(near(box.world_bounds().x, 50), "the border box itself is unchanged");
}

bool only_changes_dirty_and_invisible_skipped() {
    Node root(1);
    root.set_bounds({0, 0, 100, 100});
    Node& box = root.add_child(std::make_unique<Node>(2));
    box.set_bounds({0, 0, 20, 20});
    Node& hidden = root.add_child(std::make_unique<Node>(3));
    hidden.set_bounds({0, 0, 20, 20});
    hidden.set_visible(false);
    StubStyles styles;
    styles.set(2, styled({{"z-index", "3"},
                          {"transform", "translate(5px, 5px)"},
                          {"box-shadow", "0 0 4px #000"}}));
    styles.set(3, styled({{"z-index", "9"}}));
    sync_scene_style(root, styles);
    box.clear_dirty(Dirty::Style | Dirty::Layout | kVisual);
    const auto again = sync_scene_style(root, styles);
    return expect(again.changed_z_index == 0 && again.changed_transform == 0 &&
                      again.changed_outsets == 0,
                  "a second sync changes nothing") &&
           expect(!has_flag(box.dirty(), kVisual), "an unchanged scene stays clean") &&
           expect(hidden.z_index() == 0, "invisible subtrees are skipped") &&
           expect(again.nodes == 2, "only visible nodes are resolved");
}

bool clip_path_gates_hit_testing() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& box = root.add_child(std::make_unique<Node>(2));
    box.set_bounds({0, 0, 100, 100});
    Node& child = box.add_child(std::make_unique<Node>(3));
    child.set_bounds({0, 0, 20, 20});
    StubStyles styles;
    styles.set(2, styled({{"clip-path", "circle(40px at 50px 50px)"}}));
    const auto result = sync_scene_style(root, styles);
    bool ok = expect(result.clip_nodes == 1 && result.changed_clip == 1,
                     "the circle stores a hit shape") &&
              expect(box.has_clip_shape(), "the node reports a shape") &&
              expect(box.hit_test(50, 50), "the centre hits") &&
              expect(!box.hit_test(2, 2), "a corner outside the circle misses") &&
              expect(box.hit_test_deep(50, 50) == &box, "deep hit finds the centre") &&
              expect(box.hit_test_deep(5, 5) == nullptr,
                     "the shape clips the whole subtree, child included") &&
              expect(box.hit_test_deep(50, 15) == &box, "inside the circle above the child");

    // Percentages re-resolve when the box moves: the same style on a smaller box shrinks it.
    box.set_bounds({0, 0, 50, 50});
    styles.set(2, styled({{"clip-path", "circle(50% at 50% 50%)"}}));
    sync_scene_style(root, styles);
    ok = expect(box.hit_test(25, 25), "the smaller circle still centres") &&
         expect(!box.hit_test(45, 45), "the smaller circle cuts the old centre reach") && ok;

    // None and unsupported values clear the shape.
    styles.set(2, styled({{"clip-path", "none"}}));
    sync_scene_style(root, styles);
    ok = expect(!box.has_clip_shape() && box.hit_test(45, 45), "none clears the shape") && ok;
    styles.set(2, styled({{"clip-path", "url(#x)"}}));
    sync_scene_style(root, styles);
    ok = expect(!box.has_clip_shape() && box.hit_test(45, 45), "url() stores nothing") && ok;
    return ok;
}

bool clip_path_polygon_and_inset_hit_testing() {
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& box = root.add_child(std::make_unique<Node>(2));
    box.set_bounds({0, 0, 100, 100});
    StubStyles styles;
    styles.set(2, styled({{"clip-path", "polygon(0 0, 100% 0, 0 100%)"}}));
    sync_scene_style(root, styles);
    bool ok = expect(box.hit_test(10, 10), "polygon: inside the triangle hits") &&
              expect(!box.hit_test(90, 90), "polygon: past the hypotenuse misses");
    // The stored vertices are owned: slots added later move the node's block, the shape stays.
    box.set_automation_id(7);
    box.set_z_index(3);
    ok = expect(box.hit_test(10, 10) && !box.hit_test(90, 90) && box.automation_id() == 7,
                "polygon: the shape survives a move of the node's block") &&
         ok;
    ok =
        expect(sync_scene_style(root, styles).changed_clip == 0, "the same polygon is no change") &&
        ok;
    styles.set(2, styled({{"clip-path", "polygon(0 0, 50% 0, 0 100%)"}}));
    ok = expect(sync_scene_style(root, styles).changed_clip == 1 && !box.hit_test(60, 10),
                "one moved vertex is a new shape") &&
         ok;
    styles.set(2, styled({{"clip-path", "inset(20px round 10px)"}}));
    sync_scene_style(root, styles);
    ok = expect(box.hit_test(50, 50), "inset: the middle hits") &&
         expect(!box.hit_test(10, 50), "inset: the cut edge misses") &&
         expect(!box.hit_test(21, 21), "inset: the rounded corner cuts") && ok;

    // A steady scene re-syncs to no change.
    box.clear_dirty(Dirty::Style | Dirty::Layout | kVisual);
    const auto again = sync_scene_style(root, styles);
    return expect(again.changed_clip == 0 && !has_flag(box.dirty(), kVisual),
                  "an unchanged shape stays clean") &&
           ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = z_index_values() && ok;
    ok = z_index_passes_component_hosts() && ok;
    ok = transform_drives_bounds_and_hit_testing() && ok;
    ok = shadow_outsets_reach_damage() && ok;
    ok = only_changes_dirty_and_invisible_skipped() && ok;
    ok = clip_path_gates_hit_testing() && ok;
    ok = clip_path_polygon_and_inset_hit_testing() && ok;
    if (!ok) {
        tessera::testing::err() << "scene_style_sync: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "scene_style_sync: ok\n";
    return 0;
}

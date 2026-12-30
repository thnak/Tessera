// SPDX-License-Identifier: MIT
//
// TreeChart scene component (tree_chart.hpp), headless: the scene structure and semantics, style
// driven placement from the layout rects, expand and collapse with the tween (and reduced motion),
// pan, zoom and fit, windowing of off-screen nodes, keyboard navigation with roving focus, hit
// testing and the idle rule. No window, no gallery: the chart is mounted under a plain scene root.

#include "chart_fill_support.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/ui/chart/tree_chart.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/focus.hpp"

#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::chart_fill;
using tessera::ui::FocusManager;
using tessera::ui::Node;
namespace key = tessera::ui::key;

constexpr tessera::ui::NodeId kBase = 1000;

std::string style_of(const Node& n, std::string_view name) {
    for (const auto& d : n.inline_style()) {
        if (d.name() == name) {
            return d.is_typed() ? tessera::ui::style::inline_value_text(d.typed())
                                : std::string(d.value());
        }
    }
    return {};
}

std::string_view aria_of(const Node& n, std::string_view name) {
    for (const auto& a : n.aria_attributes()) {
        if (a.name == name) {
            return a.value;
        }
    }
    return {};
}

double px(std::string_view v) {
    return std::strtod(std::string(v).c_str(), nullptr);
}

// 0 root; 1 a, 2 b under the root; 3, 4 under a; 5 under b.
std::vector<TreeChartItem> sample() {
    std::vector<TreeChartItem> items(6);
    const std::int32_t parents[] = {kTreeNoParent, 0, 0, 1, 1, 2};
    for (std::size_t i = 0; i < items.size(); ++i) {
        items[i].parent = parents[i];
        items[i].width = 100.0f;
        items[i].height = 40.0f;
        items[i].label = "node " + std::to_string(i);
    }
    return items;
}

struct Harness {
    explicit Harness(TreeChartOptions o = {}, std::size_t* builds = nullptr)
        : chart(kBase, std::move(o), [builds](std::size_t i) {
              if (builds != nullptr) {
                  ++*builds;
              }
              auto body = std::make_unique<Node>(500000 + i);
              body->set_element_kind("Text");
              return body;
          }) {
        scene.set_element_kind("View");
        chart.set_viewport(800, 400);
        scene.add_child(chart.release_root());
        focus.set_root(scene);
        chart.set_focus_manager(&focus);
    }
    Node scene{1};
    FocusManager focus;
    TreeChart chart;
};

TreeChartOptions snapping() {
    TreeChartOptions o;
    o.animation.reduced_motion = true;
    return o;
}

void structure() {
    Harness h(snapping());
    expect(h.chart.set_items(sample()), "the sample tree is accepted");
    expect(h.chart.root()->role() == "tree", "the viewport is a tree");
    expect(h.chart.realized_count() == 6, "a small tree inside the viewport is fully realized");
    const Node* n = h.chart.node_for(3);
    expect(n != nullptr && n->role() == "treeitem" && n->children().size() == 1 &&
               n->children()[0]->id() == 500003,
           "a node wrapper holds the user subtree");
    expect(aria_of(*n, "aria-level") == "3" && aria_of(*n, "aria-posinset") == "1" &&
               aria_of(*n, "aria-setsize") == "2" && aria_of(*n, "aria-label") == "node 3",
           "level, position, set size and name");
    expect(aria_of(*n, "aria-expanded").empty(), "a leaf has no aria-expanded");
    expect(aria_of(*h.chart.node_for(1), "aria-expanded") == "true", "an open parent is expanded");
    expect(h.chart.node_for(0)->tab_index() == 0 && h.chart.node_for(1)->tab_index() == -1,
           "only the active node is a tab stop");
    expect(h.chart.node_for(1)->focusable(), "nodes are focusable");

    const auto& r = h.chart.layout().rects[4];
    const Node& w = *h.chart.node_for(4);
    expect(near(px(style_of(w, "left")), r.x, 0.01) && near(px(style_of(w, "top")), r.y, 0.01) &&
               near(px(style_of(w, "width")), 100) && style_of(w, "position") == "absolute",
           "placement is the layout rect as absolute inline styles");

    TreeChartOptions o = snapping();
    TreeChart bad(kBase, o, nullptr);
    std::vector<TreeChartItem> two(2);
    expect(!bad.set_items(two) && bad.layout_status() == TreeLayoutStatus::MultipleRoots,
           "a forest is rejected with a status");
    expect(bad.size() == 0, "a rejected data set changes nothing");
}

void collapse_snap() {
    Harness h(snapping());
    h.chart.set_items(sample());
    int changes = 0;
    h.chart.on_expanded_changed = [&](std::size_t item, bool e) {
        changes += (item == 1 && !e) ? 1 : 0;
    };
    expect(h.chart.set_expanded(1, false) && changes == 1, "collapse reports");
    expect(!h.chart.animating(), "reduced motion snaps");
    expect(h.chart.node_for(3) == nullptr && h.chart.node_for(4) == nullptr &&
               h.chart.realized_count() == 4,
           "children of a collapsed node leave the scene");
    expect(aria_of(*h.chart.node_for(1), "aria-expanded") == "false", "aria-expanded follows");
    expect(h.chart.edge_path(3).segments.empty() && !h.chart.edge_path(2).segments.empty(),
           "hidden nodes have no edge, shown ones do");
    expect(!h.chart.set_expanded(3, false) && !h.chart.set_expanded(99, true),
           "leaves cannot collapse");
    h.chart.toggle(1);
    expect(h.chart.node_for(3) != nullptr && h.chart.realized_count() == 6,
           "expand brings them back");
    expect(aria_of(*h.chart.node_for(1), "aria-expanded") == "true", "aria-expanded is true again");
}

void tweened() {
    Harness h;
    h.chart.set_items(sample());
    expect(!h.chart.animating() && !h.chart.tick(16), "a static chart is idle");
    const auto before = h.chart.current_rect(3);
    h.chart.set_expanded(1, false);
    expect(h.chart.animating(), "collapse starts a tween");
    expect(h.chart.node_for(3) != nullptr, "the child stays while it folds in");
    h.chart.tick(120);
    const auto mid = h.chart.current_rect(3);
    const auto end = h.chart.layout().rects[3];
    expect(mid.y > end.y && mid.y < before.y && h.chart.animating(),
           "mid tween rects are between the ends");
    const double alpha = px(style_of(*h.chart.node_for(3), "opacity"));
    expect(alpha > 0.0 && alpha < 1.0, "the folding node fades");
    for (int i = 0; i < 40 && h.chart.animating(); ++i) {
        h.chart.tick(16);
    }
    expect(!h.chart.animating() && h.chart.node_for(3) == nullptr,
           "the tween ends and the node is dropped");
    expect(!h.chart.tick(16), "an idle chart does nothing on tick");
    const auto settled = h.chart.current_rect(5);
    expect(near(settled.x, h.chart.layout().rects[5].x), "the settled rect equals the layout");
}

void view() {
    Harness h(snapping());
    h.chart.set_items(sample());
    h.chart.pan_by(30, 20);
    expect(near(h.chart.view().tx, 30) && near(h.chart.view().ty, 20), "pan");
    expect(style_of(*h.chart.node_for(0)->parent(), "transform") ==
               "translate(30.00px, 20.00px) scale(1.0000)",
           "the view is one transform on the content node");
    const float px0 = 200, py0 = 100;
    const float cx = (px0 - h.chart.view().tx) / h.chart.view().scale;
    const float cy = (py0 - h.chart.view().ty) / h.chart.view().scale;
    h.chart.zoom_at(2.0f, px0, py0);
    expect(near(h.chart.view().scale, 2) && near(cx * 2 + h.chart.view().tx, px0) &&
               near(cy * 2 + h.chart.view().ty, py0),
           "zoom keeps the point under the cursor fixed");
    h.chart.zoom_at(1000.0f, 0, 0);
    expect(near(h.chart.view().scale, 4), "zoom clamps to max_zoom");
    h.chart.zoom_at(1e-6f, 0, 0);
    expect(near(h.chart.view().scale, 0.1), "zoom clamps to min_zoom");

    h.chart.set_viewport(200, 100);
    h.chart.fit_to_view(10);
    const auto& b = h.chart.layout().bounds;
    const auto v = h.chart.view();
    expect(b.width * v.scale <= 200 - 20 + 0.01 && b.height * v.scale <= 100 - 20 + 0.01,
           "fit scales into the viewport");
    expect(near(v.tx + b.width * v.scale * 0.5, 100, 0.01) &&
               near(v.ty + b.height * v.scale * 0.5, 50, 0.01),
           "fit centres the tree");
    h.chart.set_viewport(8000, 4000);
    h.chart.fit_to_view(0);
    expect(near(h.chart.view().scale, 4), "fit never exceeds max_zoom");
}

void windowing() {
    std::size_t builds = 0;
    TreeChartOptions o = snapping();
    Harness h(o, &builds);
    std::vector<TreeChartItem> items(2001);
    for (std::size_t i = 1; i < items.size(); ++i) {
        items[i].parent = 0;
    }
    items[0].parent = kTreeNoParent;
    h.chart.set_items(items);
    h.chart.set_viewport(400, 200);
    expect(h.chart.realized_count() < 16 && builds >= h.chart.realized_count(),
           "only nodes in or near the viewport are built");
    expect(h.chart.node_for(1) != nullptr && h.chart.node_for(1000) == nullptr,
           "the far leaf is not built");
    const std::size_t first_builds = builds;
    h.chart.pan_by(-h.chart.layout().rects[1001].x, 0);
    expect(h.chart.node_for(1) == nullptr && h.chart.node_for(1001) != nullptr,
           "panning swaps the window");
    expect(h.chart.realized_count() < 16 && builds > first_builds,
           "the new nodes were built, the old ones dropped");
    expect(h.chart.node_for(0) != nullptr, "the active node stays realized for focus");

    TreeChartOptions all = snapping();
    all.windowing = false;
    Harness full(all);
    full.chart.set_items(items);
    expect(full.chart.realized_count() == items.size(), "windowing can be switched off");
}

void big_shapes() {
    for (const bool chain : {true, false}) {
        TreeChartOptions o = snapping();
        Harness h(o);
        std::vector<TreeChartItem> items(10000);
        for (std::size_t i = 1; i < items.size(); ++i) {
            items[i].parent = chain ? static_cast<std::int32_t>(i - 1) : 0;
        }
        expect(h.chart.set_items(std::move(items)), "a 10,000 node tree is accepted");
        expect(h.chart.realized_count() < 60,
               chain ? "a deep chain realizes only a window" : "a wide fan realizes only a window");
        h.chart.set_expanded(0, false);
        expect(h.chart.realized_count() == 1, "collapsing the root hides everything");
    }
}

void keyboard() {
    Harness h(snapping());
    h.chart.set_items(sample());
    std::size_t last = 99;
    h.chart.on_active_changed = [&](std::size_t i) { last = i; };
    expect(h.chart.active() == 0, "the root starts active");
    tessera::ui::InputEvent key_down;
    key_down.type = tessera::ui::InputEventType::KeyDown;
    h.focus.note_input(key_down); // the router notes the arrow press before the chart moves
    expect(h.chart.handle_key(key::kArrowDown) && h.chart.active() == 1 && last == 1,
           "the child key moves to the first child");
    expect(h.focus.focused() == h.chart.node_for(1), "focus follows the active node");
    expect(tessera::ui::style::has_state(h.chart.node_for(1)->pseudo_state(),
                                         tessera::ui::style::PseudoState::FocusVisible),
           "an arrow-key move shows the focus ring");
    expect(h.chart.node_for(1)->tab_index() == 0 && h.chart.node_for(0)->tab_index() == -1,
           "roving tab stop");
    expect(h.chart.handle_key(key::kArrowRight) && h.chart.active() == 2, "next sibling");
    expect(!h.chart.handle_key(key::kArrowRight) && h.chart.active() == 2,
           "no wrap past the last sibling");
    expect(h.chart.handle_key(key::kArrowLeft) && h.chart.active() == 1, "previous sibling");
    expect(h.chart.handle_key(key::kEnter) && !h.chart.expanded(1) &&
               h.chart.node_for(3) == nullptr,
           "enter collapses");
    expect(h.chart.handle_key(key::kArrowDown) && h.chart.expanded(1) && h.chart.active() == 1,
           "the child key on a collapsed node expands it");
    expect(h.chart.handle_key(key::kSpace) && !h.chart.expanded(1), "space toggles");
    h.chart.handle_key(key::kSpace);
    h.chart.handle_key(key::kArrowDown);
    expect(h.chart.active() == 3, "then it moves into the children");
    expect(h.chart.handle_key(key::kArrowUp) && h.chart.active() == 1,
           "the root key moves to the parent");
    expect(h.chart.handle_key(key::kEnd) && h.chart.active() == 5,
           "End goes to the last shown node");
    expect(h.chart.handle_key(key::kHome) && h.chart.active() == 0, "Home goes to the root");
    expect(!h.chart.handle_key(key::kArrowUp) && !h.chart.handle_key('Z'),
           "unhandled keys report false");

    // Collapsing an ancestor of the active node moves the active node and the focus up.
    h.chart.set_active(4);
    expect(h.focus.focused() == h.chart.node_for(4), "set_active focuses");
    h.chart.set_expanded(1, false);
    expect(h.chart.active() == 1 && h.focus.focused() == h.chart.node_for(1),
           "a collapse that hides the active node moves it to the collapsed ancestor");
    expect(!h.chart.set_active(3), "a hidden node cannot be made active");

    // Left-to-right trees map the arrows to the layout axes.
    TreeChartOptions o = snapping();
    o.direction = TreeDirection::LeftToRight;
    Harness l(o);
    l.chart.set_items(sample());
    expect(l.chart.handle_key(key::kArrowRight) && l.chart.active() == 1,
           "right goes to the child");
    expect(l.chart.handle_key(key::kArrowDown) && l.chart.active() == 2,
           "down is the next sibling");
    expect(l.chart.handle_key(key::kArrowLeft) && l.chart.active() == 0, "left goes to the parent");
}

void keyboard_reveal_and_hit() {
    std::vector<TreeChartItem> items(500);
    for (std::size_t i = 1; i < items.size(); ++i) {
        items[i].parent = 0;
    }
    Harness h(snapping());
    h.chart.set_items(items);
    h.chart.set_viewport(400, 200);
    h.chart.handle_key(key::kArrowDown);
    expect(h.chart.active() == 1 && h.chart.node_for(1) != nullptr, "the first child is realized");
    for (int i = 0; i < 20; ++i) {
        h.chart.handle_key(key::kArrowRight);
    }
    const auto r = h.chart.layout().rects[h.chart.active()];
    const auto v = h.chart.view();
    expect(r.x * v.scale + v.tx >= -0.01 && r.right() * v.scale + v.tx <= 400.01,
           "keyboard navigation pans the active node into view");

    const auto hit = h.chart.hit_item(r.x * v.scale + v.tx + 5, r.y * v.scale + v.ty + 5);
    expect(hit && *hit == h.chart.active(), "hit_item maps a view point to the node");
    expect(!h.chart.hit_item(-1000, -1000), "a point on empty space hits nothing");
}

} // namespace

int main() {
    structure();
    collapse_snap();
    tweened();
    view();
    windowing();
    big_shapes();
    keyboard();
    keyboard_reveal_and_hit();
    if (g_failures == 0) {
        std::puts("tree_chart_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}

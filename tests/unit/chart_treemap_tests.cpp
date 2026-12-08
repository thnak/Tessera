// SPDX-License-Identifier: MIT
// Treemap layout unit (docs/design/chart-matrix-types.md section 3): squarified rectangles, nested
// groups, ids, the depth limit, drill-down and hit testing.

#include "chart_anim_support.hpp"
#include "tessera/ui/chart/chart_treemap.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace {

using namespace tessera::ui::chart;
using tessera::rendering::rhi::Rect;
using tessera::test::chart_anim::expect;
using tessera::test::chart_anim::finish;
using tessera::test::chart_anim::near;

double area(const Rect& r) {
    return static_cast<double>(r.width) * r.height;
}

TreemapNode leaf(const char* name, double v) {
    TreemapNode n;
    n.name = name;
    n.value = v;
    return n;
}

TreemapNode sample() {
    TreemapNode root;
    root.name = "all";
    TreemapNode a;
    a.name = "A";
    a.children = {leaf("a1", 6), leaf("a2", 6), leaf("a3", 4)};
    TreemapNode b;
    b.name = "B";
    b.children = {leaf("b1", 3), leaf("b2", 2), leaf("b3", 2), leaf("b4", 1)};
    root.children = {a, b, leaf("C", 8)};
    return root;
}

void test_squarify() {
    const std::vector<double> v{6, 6, 4, 3, 2, 2, 1};
    const Rect area_r{0, 0, 600, 400};
    const auto rects = squarify(v, area_r);
    double total = 0.0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        total += area(rects[i]);
        expect(near(area(rects[i]) / area(area_r), v[i] / 24.0, 1e-4),
               "an area is proportional to its value");
        expect(rects[i].x >= -1e-3 && rects[i].right() <= 600.001f && rects[i].y >= -1e-3 &&
                   rects[i].bottom() <= 400.001f,
               "a rectangle stays inside the area");
    }
    expect(near(total, 600.0 * 400.0, 1.0), "the rectangles tile the area");
    double worst = 0.0;
    for (const Rect& r : rects) {
        worst = std::max({worst, static_cast<double>(r.width / r.height),
                          static_cast<double>(r.height / r.width)});
    }
    expect(worst < 3.0, "the rectangles are close to squares");
    for (std::size_t i = 0; i < rects.size(); ++i) {
        for (std::size_t j = i + 1; j < rects.size(); ++j) {
            const Rect &a = rects[i], &b = rects[j];
            const double ox = std::min(a.right(), b.right()) - std::max(a.x, b.x);
            const double oy = std::min(a.bottom(), b.bottom()) - std::max(a.y, b.y);
            expect(!(ox > 0.01 && oy > 0.01), "rectangles do not overlap");
        }
    }
    const auto input_order = squarify({1, 9}, Rect{0, 0, 100, 100});
    expect(area(input_order[1]) > area(input_order[0]), "the result is in input order");
    const auto bad = squarify({0, -3, std::nan(""), 2}, Rect{0, 0, 100, 100});
    expect(area(bad[0]) == 0 && area(bad[1]) == 0 && area(bad[2]) == 0 &&
               near(area(bad[3]), 10000, 1),
           "zero, negative and non-finite values get nothing");
    expect(squarify({1, 2}, Rect{0, 0, 0, 50})[0].width == 0,
           "an empty area gives empty rectangles");
}

void test_layout() {
    TreemapOptions o;
    o.area = Rect{0, 0, 400, 300};
    o.palette = {{200, 0, 0, 255}, {0, 200, 0, 255}, {0, 0, 200, 255}};
    const TreemapLayout l = layout_treemap(sample(), o);
    expect(l.diagnostics.empty(), "a valid tree has no diagnostic");
    expect(near(l.total, 16 + 8 + 8, 1e-9), "the total is the sum of the leaves");
    std::size_t groups = 0;
    std::size_t leaves = 0;
    for (const TreemapTile& t : l.tiles) {
        (t.group ? groups : leaves)++;
        expect(t.rect.x >= 0 && t.rect.right() <= 400.01f && t.rect.bottom() <= 300.01f,
               "tiles stay in the area");
        if (t.parent != kMatrixNone) {
            const Rect& p = l.tiles[t.parent].body;
            expect(t.rect.x >= p.x - 0.01f && t.rect.right() <= p.right() + 0.01f &&
                       t.rect.y >= p.y - 0.01f && t.rect.bottom() <= p.bottom() + 0.01f,
                   "a child lies inside its parent's body");
            expect(l.tiles[t.parent].body.y >= l.tiles[t.parent].rect.y + o.header - 0.01f,
                   "a group's body starts below its header");
        }
    }
    expect(groups == 2 && leaves == 8, "two groups and eight leaves");
    expect(l.tiles[0].name == "A" && l.tiles[0].id == 1,
           "the biggest top-level group comes first; ids are pre-order");
    bool c_found = false;
    for (const TreemapTile& t : l.tiles) {
        c_found = c_found || (t.name == "C" && t.id == 10 && !t.group && t.depth == 0);
    }
    expect(c_found, "leaf C has pre-order id 10");
    // Colours: children of one group share the group's palette slot (lightened).
    const TreemapTile* a1 = nullptr;
    for (const TreemapTile& t : l.tiles) {
        if (t.name == "a1") {
            a1 = &t;
        }
    }
    expect(a1 != nullptr && a1->color.r > a1->color.g && a1->depth == 1,
           "a child is a lightened tint of its group");
    // Area proportional among top-level tiles (gap 2: each loses the same border).
    const TreemapLayout again = layout_treemap(sample(), o);
    expect(again.tiles.size() == l.tiles.size() && again.tiles[3].rect.x == l.tiles[3].rect.x,
           "deterministic");
}

void test_depth_and_limits() {
    TreemapOptions o;
    o.area = Rect{0, 0, 400, 300};
    o.max_depth = 1;
    const TreemapLayout l = layout_treemap(sample(), o);
    expect(l.tiles.size() == 3, "max_depth 1 shows only the top level");
    expect(l.tiles[0].collapsed && !l.tiles[0].group,
           "a group past the limit is one collapsed tile");
    o.max_depth = 6;
    o.area = Rect{0, 0, 30, 20};
    const TreemapLayout tiny = layout_treemap(sample(), o);
    bool any_group = false;
    for (const TreemapTile& t : tiny.tiles) {
        any_group = any_group || t.group;
    }
    expect(!tiny.tiles.empty() && tiny.tiles.size() < 11, "tiles too small are not laid out");
    (void)any_group;
    TreemapNode flat;
    flat.name = "x";
    const TreemapLayout empty = layout_treemap(flat, o);
    expect(empty.tiles.empty() && !empty.diagnostics.empty(), "no children, no tiles");
    TreemapNode neg = sample();
    neg.children[2].value = -4;
    const TreemapLayout n = layout_treemap(neg, [] {
        TreemapOptions o;
        o.area = Rect{0, 0, 400, 300};
        return o;
    }());
    bool has_c = false;
    for (const TreemapTile& t : n.tiles) {
        has_c = has_c || t.name == "C";
    }
    expect(!has_c && near(n.total, 24, 1e-9), "a negative leaf is dropped");
    expect(treemap_node_count(sample()) == 11, "node count");
    expect(treemap_find(sample(), 3)->name == "a2" && treemap_find(sample(), 99) == nullptr,
           "find by id");
}

void test_drill() {
    const TreemapNode root = sample();
    TreemapDrill d;
    expect(d.focus() == 0 && d.path().empty(), "starts at the root");
    expect(!d.drill(root, 9), "a leaf cannot be drilled into");
    expect(!d.drill(root, 99), "an unknown id is refused");
    expect(d.drill(root, 5), "drill into group B (id 5)");
    expect(d.focus() == 5, "the focus is B");
    expect(!d.drill(root, 1), "a sibling is not inside the view root");
    TreemapOptions o;
    o.area = Rect{0, 0, 400, 300};
    o.focus = d.focus();
    const TreemapLayout l = layout_treemap(root, o);
    expect(l.tiles.size() == 4 && l.tiles[0].name == "b1" && near(l.total, 8, 1e-9),
           "only B's children are laid out");
    expect(l.breadcrumb.size() == 2 && l.breadcrumb_names[1] == "B" && l.breadcrumb[1] == 5,
           "breadcrumb");
    expect(l.tiles[0].depth == 0 && near(l.tiles[0].share, 3.0 / 8.0, 1e-9),
           "shares are of the view root");
    expect(d.up() && d.focus() == 0 && !d.up(), "up returns, and stops at the root");
    TreemapDrill stale;
    expect(stale.drill(root, 1), "drill A");
    TreemapNode changed = leaf("flat", 1);
    stale.validate(changed);
    expect(stale.focus() == 0, "validate drops a path the tree no longer has");
    o.focus = 1234;
    const TreemapLayout bad = layout_treemap(root, o);
    expect(bad.focus == 0 && !bad.diagnostics.empty(), "an unknown focus falls back to the root");
}

void test_hit() {
    TreemapOptions o;
    o.area = Rect{0, 0, 400, 300};
    const TreemapLayout l = layout_treemap(sample(), o);
    const Rect& r = l.tiles[1].rect; // a1
    const auto hit = treemap_tile_at(l, {r.x + r.width * 0.5f, r.y + r.height * 0.5f});
    expect(hit != kMatrixNone && l.tiles[hit].depth >= 0, "the centre of a tile hits a tile");
    const std::size_t deep = treemap_tile_at(l, {l.tiles[1].rect.x + 1, l.tiles[1].rect.y + 1});
    expect(deep != kMatrixNone &&
               l.tiles[deep].rect.contains(l.tiles[1].rect.x + 1, l.tiles[1].rect.y + 1),
           "the hit tile holds the point");
    bool deepest = true;
    for (std::size_t i = deep + 1; i < l.tiles.size(); ++i) {
        deepest =
            deepest && !l.tiles[i].rect.contains(l.tiles[1].rect.x + 1, l.tiles[1].rect.y + 1);
    }
    expect(deepest, "no later (deeper) tile holds it");
    expect(treemap_tile_at(l, {-5, -5}) == kMatrixNone, "outside hits nothing");
}

} // namespace

int main() {
    test_squarify();
    test_layout();
    test_depth_and_limits();
    test_drill();
    test_hit();
    return finish("chart_treemap");
}

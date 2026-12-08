// SPDX-License-Identifier: MIT
//
// Tree edge routing (chart_tree_edge.hpp): anchors per direction and the three path shapes.

#include "chart_fill_support.hpp"
#include "tessera/ui/chart/chart_tree_edge.hpp"

#include <cstdio>
#include <tuple>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::chart_fill;
using tessera::rendering::path::SegmentKind;
using tessera::rendering::rhi::Rect;

const Rect kParent{100, 0, 100, 40};
const Rect kChild{0, 88, 60, 40};

void anchors() {
    auto [a, b] = tree_edge_anchors(kParent, kChild, TreeDirection::TopToBottom);
    expect(near(a.x, 150) && near(a.y, 40) && near(b.x, 30) && near(b.y, 88),
           "top-to-bottom anchors");
    std::tie(a, b) = tree_edge_anchors(kParent, kChild, TreeDirection::BottomToTop);
    expect(near(a.x, 150) && near(a.y, 0) && near(b.x, 30) && near(b.y, 128),
           "bottom-to-top anchors");
    std::tie(a, b) = tree_edge_anchors(kParent, kChild, TreeDirection::LeftToRight);
    expect(near(a.x, 200) && near(a.y, 20) && near(b.x, 0) && near(b.y, 108),
           "left-to-right anchors");
    std::tie(a, b) = tree_edge_anchors(kParent, kChild, TreeDirection::RightToLeft);
    expect(near(a.x, 100) && near(a.y, 20) && near(b.x, 60) && near(b.y, 108),
           "right-to-left anchors");
}

void shapes() {
    TreeEdgeOptions o;
    o.style = TreeEdgeStyle::Straight;
    auto p = route_tree_edge(kParent, kChild, o);
    expect(p.segments.size() == 2 && p.segments[0].kind == SegmentKind::move_to &&
               p.segments[1].kind == SegmentKind::line_to && near(p.segments[1].p0.x, 30) &&
               near(p.segments[1].p0.y, 88),
           "a straight edge is one line between the anchors");

    o.style = TreeEdgeStyle::Curved;
    p = route_tree_edge(kParent, kChild, o);
    expect(p.segments.size() == 2 && p.segments[1].kind == SegmentKind::cubic_to,
           "a curved edge is one cubic");
    expect(near(p.segments[1].p0.x, 150) && near(p.segments[1].p0.y, 64) &&
               near(p.segments[1].p1.x, 30) && near(p.segments[1].p1.y, 64) &&
               near(p.segments[1].p2.x, 30) && near(p.segments[1].p2.y, 88),
           "the cubic leaves and arrives along the depth axis through the midline");

    o.style = TreeEdgeStyle::Orthogonal;
    p = route_tree_edge(kParent, kChild, o);
    expect(p.segments.size() == 4, "an elbow has three lines");
    expect(near(p.segments[1].p0.x, 150) && near(p.segments[1].p0.y, 64) &&
               near(p.segments[2].p0.x, 30) && near(p.segments[2].p0.y, 64) &&
               near(p.segments[3].p0.x, 30) && near(p.segments[3].p0.y, 88),
           "the elbow runs down, across the bus, and down");
    o.bus_ratio = 0.25f;
    p = route_tree_edge(kParent, kChild, o);
    expect(near(p.segments[1].p0.y, 52), "bus_ratio moves the bus between the levels");

    const Rect aligned{100, 88, 100, 40};
    p = route_tree_edge(kParent, aligned, o);
    expect(p.segments.size() == 2, "an aligned child needs no elbow");

    o.direction = TreeDirection::LeftToRight;
    o.bus_ratio = 0.5f;
    p = route_tree_edge(kParent, kChild, o);
    expect(p.segments.size() == 4 && near(p.segments[1].p0.x, 100) &&
               near(p.segments[1].p0.y, 20) && near(p.segments[2].p0.x, 100) &&
               near(p.segments[2].p0.y, 108),
           "left-to-right swaps the axes");
    o.bus_ratio = 5.0f;
    p = route_tree_edge(kParent, kChild, o);
    expect(near(p.segments[1].p0.x, 0), "bus_ratio is clamped to the anchors");
}

} // namespace

int main() {
    anchors();
    shapes();
    if (g_failures == 0) {
        std::puts("chart_tree_edge_tests: ok");
    }
    return g_failures == 0 ? 0 : 1;
}

// SPDX-License-Identifier: MIT
//
// FlowFigure route geometry (ADR-135): straight, orthogonal and curved (slice 16) routes
// compile to MotionPaths/flattened polylines between the same portals. Split out of
// flow_figure_build_tests.cpp so each file stays under the size limit; the helpers below are
// the same small ones that file uses.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/figure/flow_figure.hpp"
#include "tessera/ui/figure/flow_figure_spec.hpp"

#include <cmath>
#include <cstddef>

namespace {

using tessera::rendering::path::PointF;
using tessera::testing::err;
using tessera::ui::figure::build_flow_figure;
using tessera::ui::figure::CompiledEdge;
using tessera::ui::figure::CompiledFlowFigure;
using tessera::ui::figure::FlowEdgeId;
using tessera::ui::figure::FlowEdgeSpec;
using tessera::ui::figure::FlowFigureSpec;
using tessera::ui::figure::FlowLabelAlign;
using tessera::ui::figure::FlowNodeId;
using tessera::ui::figure::FlowNodeSpec;
using tessera::ui::figure::FlowRouteKind;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        err() << "flow-routes: " << message << "\n";
        ++failures;
    }
    return condition;
}

// FlowNodeSpec: id, box, label, align, corner_radius, fill, border, label_color.
FlowNodeSpec box_node(FlowNodeId id, float x, float y, float w, float h) {
    return FlowNodeSpec{
        .id = id, .box = {x, y, w, h}, .label = "", .label_align = FlowLabelAlign::Center};
}

// FlowEdgeSpec: id, from, to, route, waypoints, color, width, reveal, reveal_easing.
FlowEdgeSpec edge_of(FlowEdgeId id, FlowNodeId from, FlowNodeId to, FlowRouteKind route) {
    return FlowEdgeSpec{.id = id, .from = from, .to = to, .route = route, .width = 0.0F};
}

const CompiledEdge* edge_by_id(const CompiledFlowFigure& figure, FlowEdgeId id) {
    for (const CompiledEdge& edge : figure.edges) {
        if (edge.spec.id == id) {
            return &edge;
        }
    }
    return nullptr;
}

void straight_vs_orthogonal() {
    FlowFigureSpec spec;
    spec.size = {200, 120};
    spec.nodes = {box_node(1, 0.0F, 0.0F, 40.0F, 20.0F), box_node(2, 100.0F, 60.0F, 40.0F, 20.0F)};
    spec.edges = {edge_of(1, 1, 2, FlowRouteKind::Straight),
                  edge_of(2, 1, 2, FlowRouteKind::Orthogonal)};
    auto built = build_flow_figure(spec);
    if (!expect(built.has_value(), "a two-node figure builds with both route kinds")) {
        return;
    }
    const CompiledEdge* straight = edge_by_id(*built, 1);
    const CompiledEdge* orthogonal = edge_by_id(*built, 2);
    if (!expect(straight != nullptr && orthogonal != nullptr, "both routes compile")) {
        return;
    }
    const auto flat_points = [](const CompiledEdge& edge) {
        std::size_t total = 0;
        for (const auto& subpath : edge.flat) {
            total += subpath.size();
        }
        return total;
    };
    expect(flat_points(*straight) >= 2, "the straight route keeps its two endpoints");
    expect(flat_points(*orthogonal) >= 3,
           "the orthogonal route bends through at least one mid-point");
    expect(flat_points(*orthogonal) >= flat_points(*straight),
           "orthogonal flattening is at least as dense");
    expect(orthogonal->length >= straight->length,
           "the orthogonal route is never shorter than the straight one");
}

void curved_route() {
    // ADR-135 slice 16: one cubic between the orthogonal portals. Same two-node fixture as
    // straight_vs_orthogonal; the curve must be longer than the straight portal segment,
    // shorter than the square orthogonal detour, and flattened densely.
    FlowFigureSpec spec;
    spec.size = {200, 120};
    spec.nodes = {box_node(1, 0.0F, 0.0F, 40.0F, 20.0F), box_node(2, 100.0F, 60.0F, 40.0F, 20.0F)};
    spec.edges = {edge_of(1, 1, 2, FlowRouteKind::Straight),
                  edge_of(2, 1, 2, FlowRouteKind::Orthogonal),
                  edge_of(3, 1, 2, FlowRouteKind::Curved)};
    auto built = build_flow_figure(spec);
    if (!expect(built.has_value(), "a two-node figure builds with the curved route")) {
        return;
    }
    const CompiledEdge* straight = edge_by_id(*built, 1);
    const CompiledEdge* orthogonal = edge_by_id(*built, 2);
    const CompiledEdge* curved = edge_by_id(*built, 3);
    if (!expect(straight != nullptr && orthogonal != nullptr && curved != nullptr,
                "all three routes compile")) {
        return;
    }
    expect(curved->length > straight->length, "the curve is longer than the straight portal line");
    expect(curved->length < orthogonal->length,
           "the curve is shorter than the square orthogonal detour");
    std::size_t curved_points = 0;
    bool near_mid = false;
    for (const auto& subpath : curved->flat) {
        curved_points += subpath.size();
        for (const auto& point : subpath) {
            if (std::abs(point.x - 70.0F) < 6.0F && std::abs(point.y - 40.0F) < 6.0F) {
                near_mid = true;
            }
        }
    }
    expect(curved_points > 8, "the cubic flattens to a dense polyline");
    expect(near_mid, "the flattened curve passes through the portal midpoint region");
}

void smooth_waypoints() {
    // ADR-135 slice 25: Smooth is a Catmull-Rom spline through authored waypoints. It
    // interpolates every waypoint, flattens densely, and cuts the corner that the raw
    // polyline through the same points would take.
    FlowFigureSpec spec;
    spec.size = {220, 120};
    spec.nodes = {box_node(1, 0.0F, 40.0F, 20.0F, 20.0F), box_node(2, 200.0F, 40.0F, 20.0F, 20.0F)};
    FlowEdgeSpec smooth = edge_of(1, 1, 2, FlowRouteKind::Smooth);
    smooth.waypoints = {{10.0F, 50.0F}, {60.0F, 5.0F}, {120.0F, 95.0F}, {210.0F, 50.0F}};
    FlowEdgeSpec bent = edge_of(2, 1, 2, FlowRouteKind::Orthogonal);
    bent.waypoints = smooth.waypoints;
    FlowEdgeSpec pair = edge_of(3, 1, 2, FlowRouteKind::Smooth);
    pair.waypoints = {{10.0F, 50.0F}, {210.0F, 50.0F}};
    FlowEdgeSpec portal = edge_of(4, 1, 2, FlowRouteKind::Orthogonal);
    FlowEdgeSpec smooth_portal = edge_of(5, 1, 2, FlowRouteKind::Smooth);
    spec.edges = {smooth, bent, pair, portal, smooth_portal};
    auto built = build_flow_figure(spec);
    if (!expect(built.has_value(), "the smooth fixture builds")) {
        return;
    }
    const CompiledEdge* spline = edge_by_id(*built, 1);
    const CompiledEdge* polyline = edge_by_id(*built, 2);
    const CompiledEdge* two_points = edge_by_id(*built, 3);
    const CompiledEdge* orthogonal = edge_by_id(*built, 4);
    const CompiledEdge* smooth_without = edge_by_id(*built, 5);
    if (!expect(spline != nullptr && polyline != nullptr && two_points != nullptr &&
                    orthogonal != nullptr && smooth_without != nullptr,
                "all smooth variants compile")) {
        return;
    }
    expect(spline->length > 0.0F && polyline->length > 0.0F, "both waypoint routes have length");
    std::size_t spline_points = 0;
    for (const auto& subpath : spline->flat) {
        spline_points += subpath.size();
    }
    expect(spline_points > polyline->flat.front().size() + 4,
           "the spline flattens more densely than the raw polyline");

    const auto near_point = [](const CompiledEdge& edge, float x, float y) {
        for (const auto& subpath : edge.flat) {
            for (const auto& point : subpath) {
                if (std::abs(point.x - x) < 2.0F && std::abs(point.y - y) < 2.0F) {
                    return true;
                }
            }
        }
        return false;
    };
    expect(near_point(*spline, 60.0F, 5.0F) && near_point(*spline, 120.0F, 95.0F),
           "the spline interpolates its interior waypoints");
    // The second span's cubic midpoint is (87.5, 55.6) by the Catmull-Rom control formula,
    // visibly off the straight P1->P2 segment (y ~= 46 there), unlike the raw polyline.
    bool near_spline_mid = false;
    bool near_polyline_mid = false;
    for (const auto& subpath : spline->flat) {
        for (const auto& point : subpath) {
            if (std::abs(point.x - 87.5F) < 4.0F && std::abs(point.y - 55.6F) < 4.0F) {
                near_spline_mid = true;
            }
        }
    }
    for (const auto& subpath : polyline->flat) {
        for (const auto& point : subpath) {
            if (std::abs(point.x - 87.5F) < 4.0F && std::abs(point.y - 55.6F) < 4.0F) {
                near_polyline_mid = true;
            }
        }
    }
    expect(near_spline_mid && !near_polyline_mid, "the spline bows off the raw waypoint polyline");
    expect(std::abs(two_points->length - 200.0F) < 1e-3F,
           "two waypoints stay a plain segment under Smooth");
    expect(std::abs(smooth_without->length - orthogonal->length) < 1e-3F,
           "Smooth without waypoints falls back to the orthogonal portals");
}

void orthogonal_avoidance() {
    // ADR-135 slice 26: the dominant-axis orthogonal route is kept unless a third node's
    // interior blocks it, then the other axis' portals are tried once; if both are blocked
    // the dominant route is kept unchanged.
    const auto first_point = [](const CompiledEdge& edge) {
        return edge.flat.empty() || edge.flat.front().empty() ? PointF{-1.0F, -1.0F}
                                                              : edge.flat.front().front();
    };
    const auto near_point = [](PointF a, float x, float y) {
        return std::abs(a.x - x) < 1e-3F && std::abs(a.y - y) < 1e-3F;
    };

    // A{0,0,40,20} -> C{140,60,40,20}: dominant route leaves A's right side at (40,10) and
    // bends at x=90. Blocker B{80,20,20,20} covers x=90 but only touches (never crosses) the
    // alternate route's midline y=40, so the fallback leaves A's bottom at (20,20).
    {
        FlowFigureSpec spec;
        spec.size = {200, 100};
        spec.nodes = {box_node(1, 0.0F, 0.0F, 40.0F, 20.0F),
                      box_node(2, 140.0F, 60.0F, 40.0F, 20.0F),
                      box_node(3, 80.0F, 20.0F, 20.0F, 20.0F)};
        spec.edges = {edge_of(1, 1, 2, FlowRouteKind::Orthogonal)};
        auto built = build_flow_figure(spec);
        if (!expect(built.has_value(), "the avoidance fixture builds")) {
            return;
        }
        const CompiledEdge* edge = edge_by_id(*built, 1);
        if (!expect(edge != nullptr, "the avoidance edge compiles")) {
            return;
        }
        expect(near_point(first_point(*edge), 20.0F, 20.0F),
               "a blocked dominant route falls back to the other axis portals");
    }

    // Same pair without the blocker: the dominant portals are unchanged.
    {
        FlowFigureSpec spec;
        spec.size = {200, 100};
        spec.nodes = {box_node(1, 0.0F, 0.0F, 40.0F, 20.0F),
                      box_node(2, 140.0F, 60.0F, 40.0F, 20.0F)};
        spec.edges = {edge_of(1, 1, 2, FlowRouteKind::Orthogonal)};
        auto built = build_flow_figure(spec);
        if (!expect(built.has_value(), "the unblocked fixture builds")) {
            return;
        }
        const CompiledEdge* edge = edge_by_id(*built, 1);
        if (!expect(edge != nullptr, "the unblocked edge compiles")) {
            return;
        }
        expect(near_point(first_point(*edge), 40.0F, 10.0F),
               "an unblocked route keeps the dominant portals");
    }

    // D{0,30,80,20} sits across the alternate route's vertical leg at x=20, so both axes are
    // blocked and the dominant route is kept as-is.
    {
        FlowFigureSpec spec;
        spec.size = {200, 100};
        spec.nodes = {
            box_node(1, 0.0F, 0.0F, 40.0F, 20.0F), box_node(2, 140.0F, 60.0F, 40.0F, 20.0F),
            box_node(3, 80.0F, 20.0F, 20.0F, 20.0F), box_node(4, 0.0F, 30.0F, 80.0F, 20.0F)};
        spec.edges = {edge_of(1, 1, 2, FlowRouteKind::Orthogonal)};
        auto built = build_flow_figure(spec);
        if (!expect(built.has_value(), "the both-blocked fixture builds")) {
            return;
        }
        const CompiledEdge* edge = edge_by_id(*built, 1);
        if (!expect(edge != nullptr, "the both-blocked edge compiles")) {
            return;
        }
        expect(near_point(first_point(*edge), 40.0F, 10.0F),
               "a doubly blocked route keeps the dominant portals");
    }
}

} // namespace

int main() {
    straight_vs_orthogonal();
    curved_route();
    smooth_waypoints();
    orthogonal_avoidance();
    return failures == 0 ? 0 : 1;
}

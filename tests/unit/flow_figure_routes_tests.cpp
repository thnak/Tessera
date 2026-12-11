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

} // namespace

int main() {
    straight_vs_orthogonal();
    curved_route();
    return failures == 0 ? 0 : 1;
}

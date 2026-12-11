// SPDX-License-Identifier: MIT

#include "flow_figure_internal.hpp"
#include "tessera/ui/figure/flow_figure.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <unordered_map>
#include <utility>

namespace tessera::ui::figure {
namespace {

using rendering::path::PathSegment;
using rendering::path::PointF;
using rendering::path::SegmentKind;

FlowFigureError fail(FlowFigureErrorCode code, std::uint32_t ref, std::string_view message) {
    return FlowFigureError{code, ref, message};
}

bool finite(float value) noexcept {
    return std::isfinite(value);
}

bool finite(PointF point) noexcept {
    return finite(point.x) && finite(point.y);
}

bool finite_rect(const rhi::Rect& rect) noexcept {
    return finite(rect.x) && finite(rect.y) && finite(rect.width) && finite(rect.height);
}

PointF centre(const rhi::Rect& rect) noexcept {
    return {rect.x + rect.width * 0.5F, rect.y + rect.height * 0.5F};
}

std::vector<PathSegment> segments_from_points(std::span<const PointF> points) {
    std::vector<PathSegment> out;
    if (points.empty()) {
        return out;
    }
    out.reserve(points.size());
    out.push_back(PathSegment{SegmentKind::move_to, points.front(), {}, {}});
    for (std::size_t i = 1; i < points.size(); ++i) {
        out.push_back(PathSegment{SegmentKind::line_to, points[i], {}, {}});
    }
    return out;
}

// Orthogonal portal: leave the source box on the side facing the target, travel at mid-gap,
// then enter the target side. The dominant axis picks the portal pair: a mostly-horizontal
// relation leaves through a vertical side and bends at mid-gap x; a mostly-vertical one
// leaves through a horizontal side and bends at mid-gap y. Picking by dx alone sent a
// vertically stacked pair out of the right sides, so the route hugged the right edges and
// its end stamps poked past the boxes as stray dots.
std::vector<PointF> orthogonal_points(const rhi::Rect& from, const rhi::Rect& to) {
    const PointF fc = centre(from);
    const PointF tc = centre(to);
    const float dx = tc.x - fc.x;
    const float dy = tc.y - fc.y;
    if (std::abs(dy) > std::abs(dx)) {
        const bool downward = dy > 0.0F;
        const PointF a{fc.x, downward ? from.bottom() : from.y};
        const PointF b{tc.x, downward ? to.y : to.bottom()};
        const float mid_y = (a.y + b.y) * 0.5F;
        if (std::abs(b.x - a.x) < 0.01F) {
            return {a, b};
        }
        return {a, {a.x, mid_y}, {b.x, mid_y}, b};
    }
    const bool to_right = dx >= 0.0F;
    const PointF a{to_right ? from.right() : from.x, fc.y};
    const PointF b{to_right ? to.x : to.right(), tc.y};
    const float mid_x = (a.x + b.x) * 0.5F;
    if (std::abs(b.y - a.y) < 0.01F) {
        return {a, b};
    }
    return {a, {mid_x, a.y}, {mid_x, b.y}, b};
}

std::vector<PointF> straight_points(const rhi::Rect& from, const rhi::Rect& to) {
    const PointF fc = centre(from);
    const PointF tc = centre(to);
    const bool to_right = tc.x >= fc.x;
    return {{to_right ? from.right() : from.x, fc.y}, {to_right ? to.x : to.right(), tc.y}};
}

bool empty_window(const anim::TimeRange& window) noexcept {
    return !(window.end > window.begin);
}

bool valid_window(const anim::TimeRange& window) noexcept {
    return std::isfinite(window.begin) && std::isfinite(window.end) && window.begin >= 0.0 &&
           window.end >= window.begin;
}

// One task leg before Timeline tracks exist: reveal derivation and duration both need the
// resolved schedule, so legs are computed first and tracks are added afterwards.
struct PendingLeg {
    std::size_t edge = 0;
    double depart = 0.0;
    double arrive = 0.0;
    anim::Easing easing{};
};

} // namespace

FlowFigureBuilder::FlowFigureBuilder(FlowFigureTheme theme) {
    spec_.theme = theme;
}

FlowNodeId FlowFigureBuilder::add_node(FlowNodeSpec node) {
    if (node.id == kNoFlowNode) {
        node.id = next_node_++;
    } else if (node.id >= next_node_) {
        next_node_ = node.id + 1;
    }
    spec_.nodes.push_back(std::move(node));
    return spec_.nodes.back().id;
}

FlowEdgeId FlowFigureBuilder::add_edge(FlowEdgeSpec edge) {
    if (edge.id == kNoFlowEdge) {
        edge.id = next_edge_++;
    } else if (edge.id >= next_edge_) {
        next_edge_ = edge.id + 1;
    }
    spec_.edges.push_back(std::move(edge));
    return spec_.edges.back().id;
}

FlowTaskId FlowFigureBuilder::add_task(FlowTaskSpec task) {
    if (task.id == kNoFlowTask) {
        task.id = next_task_++;
    } else if (task.id >= next_task_) {
        next_task_ = task.id + 1;
    }
    spec_.tasks.push_back(std::move(task));
    return spec_.tasks.back().id;
}

FlowCueId FlowFigureBuilder::add_cue(FlowCueSpec cue) {
    if (cue.id == kNoFlowCue) {
        cue.id = next_cue_++;
    } else if (cue.id >= next_cue_) {
        next_cue_ = cue.id + 1;
    }
    spec_.cues.push_back(std::move(cue));
    return spec_.cues.back().id;
}

void FlowFigureBuilder::add_emphasis(FlowEmphasisSpec emphasis) {
    spec_.emphasis.push_back(std::move(emphasis));
}

void FlowFigureBuilder::set_size(rhi::Extent2D size) {
    spec_.size = size;
}

void FlowFigureBuilder::set_duration(double seconds) {
    spec_.duration = seconds;
}

void FlowFigureBuilder::set_hold(double seconds) {
    spec_.hold = seconds;
}

std::expected<CompiledFlowFigure, FlowFigureError>
FlowFigureBuilder::build(const FlowFigureBuildOptions& options) const {
    return build_flow_figure(spec_, options);
}

std::expected<CompiledFlowFigure, FlowFigureError>
build_flow_figure(FlowFigureSpec spec, const FlowFigureBuildOptions& options) {
    const FlowFigureTheme theme = spec.theme;
    if (!(std::isfinite(theme.task_speed) && theme.task_speed > 0.0F) ||
        !std::isfinite(options.min_travel_seconds) || options.min_travel_seconds < 0.0 ||
        !std::isfinite(spec.duration) || spec.duration < 0.0 || !std::isfinite(spec.hold) ||
        spec.hold < 0.0 || !std::isfinite(theme.reveal_stagger) || theme.reveal_stagger < 0.0 ||
        !std::isfinite(theme.reveal_min_seconds) || theme.reveal_min_seconds < 0.0) {
        return std::unexpected(fail(FlowFigureErrorCode::InvalidTiming, 0,
                                    "figure timing values must be finite and non-negative"));
    }
    if (spec.nodes.empty() && spec.edges.empty() && spec.tasks.empty()) {
        return std::unexpected(
            fail(FlowFigureErrorCode::EmptyFigure, 0, "a figure needs nodes, edges, or tasks"));
    }
    if (spec.size.width == 0U || spec.size.height == 0U) {
        float max_x = 0.0F;
        float max_y = 0.0F;
        for (const FlowNodeSpec& node : spec.nodes) {
            max_x = std::max(max_x, node.box.x + node.box.width);
            max_y = std::max(max_y, node.box.y + node.box.height);
        }
        spec.size.width = static_cast<std::uint32_t>(std::ceil(std::max(0.0F, max_x)));
        spec.size.height = static_cast<std::uint32_t>(std::ceil(std::max(0.0F, max_y)));
    }

    // Resolve ids first (raw specs may leave 0), then validate and index by true position.
    std::unordered_map<FlowNodeId, std::size_t> node_index;
    {
        std::uint32_t next = 1;
        for (std::size_t i = 0; i < spec.nodes.size(); ++i) {
            FlowNodeSpec& node = spec.nodes[i];
            if (node.id == kNoFlowNode) {
                while (node_index.contains(next)) {
                    ++next;
                }
                node.id = next++;
            }
            if (!finite_rect(node.box) || !(node.box.width > 0.0F) || !(node.box.height > 0.0F)) {
                return std::unexpected(fail(FlowFigureErrorCode::InvalidBox, node.id,
                                            "node boxes need positive size"));
            }
            if (!node_index.emplace(node.id, i).second) {
                return std::unexpected(fail(FlowFigureErrorCode::DuplicateFlowNodeId, node.id,
                                            "duplicate flow node id"));
            }
        }
    }
    std::unordered_map<FlowEdgeId, std::size_t> edge_index;
    {
        std::uint32_t next = 1;
        for (std::size_t i = 0; i < spec.edges.size(); ++i) {
            FlowEdgeSpec& edge = spec.edges[i];
            if (edge.id == kNoFlowEdge) {
                while (edge_index.contains(next)) {
                    ++next;
                }
                edge.id = next++;
            }
            if (!edge_index.emplace(edge.id, i).second) {
                return std::unexpected(
                    fail(FlowFigureErrorCode::DuplicateEdgeId, edge.id, "duplicate flow edge id"));
            }
        }
    }
    std::uint32_t next_task = 1;
    for (FlowTaskSpec& task : spec.tasks) {
        if (task.id == kNoFlowTask) {
            task.id = next_task++;
        }
    }
    std::uint32_t next_cue = 1;
    for (FlowCueSpec& cue : spec.cues) {
        if (cue.id == kNoFlowCue) {
            cue.id = next_cue++;
        }
    }

    CompiledFlowFigure out;
    out.theme = theme;
    out.size = spec.size;
    out.nodes = spec.nodes;

    // Edges: resolve endpoints, route geometry, flatten once.
    out.edges.reserve(spec.edges.size());
    for (const FlowEdgeSpec& edge_spec : spec.edges) {
        const auto from_it = node_index.find(edge_spec.from);
        const auto to_it = node_index.find(edge_spec.to);
        if (from_it == node_index.end()) {
            return std::unexpected(fail(FlowFigureErrorCode::UnknownFlowNode, edge_spec.from,
                                        "edge source node does not exist"));
        }
        if (to_it == node_index.end()) {
            return std::unexpected(fail(FlowFigureErrorCode::UnknownFlowNode, edge_spec.to,
                                        "edge target node does not exist"));
        }
        std::vector<PointF> points;
        if (!edge_spec.waypoints.empty()) {
            points = edge_spec.waypoints;
        } else if (edge_spec.route == FlowRouteKind::Straight) {
            points = straight_points(out.nodes[from_it->second].box, out.nodes[to_it->second].box);
        } else {
            points =
                orthogonal_points(out.nodes[from_it->second].box, out.nodes[to_it->second].box);
        }
        if (points.size() < 2) {
            return std::unexpected(fail(FlowFigureErrorCode::NoRouteGeometry, edge_spec.id,
                                        "edge has no route points"));
        }
        for (const PointF& point : points) {
            if (!finite(point)) {
                return std::unexpected(fail(FlowFigureErrorCode::NonFiniteValue, edge_spec.id,
                                            "route point is not finite"));
            }
        }
        CompiledEdge edge;
        edge.spec = edge_spec;
        edge.path = anim::MotionPath(segments_from_points(points));
        edge.flat = edge.path.polyline_to(1.0F);
        edge.length = edge.path.length();
        if (!(edge.length > 0.0F)) {
            return std::unexpected(fail(FlowFigureErrorCode::NoRouteGeometry, edge_spec.id,
                                        "edge route has no length"));
        }
        float cumulative = 0.0F;
        for (const auto& subpath : edge.flat) {
            for (std::size_t i = 1; i < subpath.size(); ++i) {
                cumulative +=
                    std::hypot(subpath[i].x - subpath[i - 1].x, subpath[i].y - subpath[i - 1].y);
            }
            edge.flat_end.push_back(cumulative);
        }
        out.edges.push_back(std::move(edge));
    }

    auto find_edge = [&](FlowNodeId from, FlowNodeId to, FlowEdgeId via,
                         std::size_t& index) -> std::expected<bool, FlowFigureError> {
        if (via != kNoFlowEdge) {
            const auto it = edge_index.find(via);
            if (it == edge_index.end()) {
                return std::unexpected(fail(FlowFigureErrorCode::UnknownFlowEdge, via,
                                            "task step via edge does not exist"));
            }
            index = it->second;
            return true;
        }
        std::optional<std::size_t> found;
        for (std::size_t i = 0; i < out.edges.size(); ++i) {
            const FlowEdgeSpec& candidate = out.edges[i].spec;
            if (candidate.from == from && candidate.to == to) {
                if (found.has_value()) {
                    return std::unexpected(
                        fail(FlowFigureErrorCode::AmbiguousRoute, from,
                             "multiple edges connect these steps; name one with via"));
                }
                found = i;
            }
        }
        if (!found.has_value()) {
            return std::unexpected(fail(FlowFigureErrorCode::NoRouteBetweenSteps, from,
                                        "no edge connects these steps"));
        }
        index = *found;
        return true;
    };

    // Tasks: resolve the full schedule before any Timeline track exists.
    double content_end = 0.0;
    std::vector<std::vector<PendingLeg>> pending_tasks;
    pending_tasks.reserve(spec.tasks.size());
    for (const FlowTaskSpec& task_spec : spec.tasks) {
        if (task_spec.steps.empty()) {
            return std::unexpected(
                fail(FlowFigureErrorCode::NoRouteBetweenSteps, task_spec.id, "a task needs steps"));
        }
        if (!std::isfinite(task_spec.start) || task_spec.start < 0.0) {
            return std::unexpected(fail(FlowFigureErrorCode::InvalidTiming, task_spec.id,
                                        "task start must be finite"));
        }
        std::vector<PendingLeg> legs;
        double t = task_spec.start;
        for (std::size_t i = 0; i < task_spec.steps.size(); ++i) {
            const FlowStepSpec& step = task_spec.steps[i];
            if (!node_index.contains(step.at)) {
                return std::unexpected(fail(FlowFigureErrorCode::UnknownFlowNode, step.at,
                                            "task step node does not exist"));
            }
            if (!std::isfinite(step.hold) || step.hold < 0.0 || !std::isfinite(step.travel) ||
                step.travel < 0.0) {
                return std::unexpected(fail(FlowFigureErrorCode::InvalidTiming, task_spec.id,
                                            "step timing is invalid"));
            }
            const double depart = t + step.hold;
            if (i + 1 < task_spec.steps.size()) {
                std::size_t edge_pos = 0;
                auto resolved = find_edge(step.at, task_spec.steps[i + 1].at, step.via, edge_pos);
                if (!resolved) {
                    return std::unexpected(resolved.error());
                }
                const double derived = static_cast<double>(out.edges[edge_pos].length) /
                                       static_cast<double>(theme.task_speed);
                const double travel =
                    step.travel > 0.0 ? step.travel : std::max(options.min_travel_seconds, derived);
                legs.push_back(PendingLeg{edge_pos, depart, depart + travel, step.travel_easing});
                t = depart + travel;
            } else {
                t = depart;
            }
        }
        content_end = std::max(content_end, t);
        pending_tasks.push_back(std::move(legs));
    }

    for (const FlowCueSpec& cue : spec.cues) {
        if (cue.target != kNoFlowNode && !node_index.contains(cue.target)) {
            return std::unexpected(fail(FlowFigureErrorCode::UnknownFlowNode, cue.target,
                                        "cue target does not exist"));
        }
        if (!finite(cue.position) || !valid_window(cue.window) || !std::isfinite(cue.fade_in) ||
            cue.fade_in < 0.0 || !std::isfinite(cue.fade_out) || cue.fade_out < 0.0) {
            return std::unexpected(
                fail(FlowFigureErrorCode::InvalidTiming, cue.id, "cue timing is invalid"));
        }
        content_end = std::max(content_end, cue.window.end);
    }
    for (const FlowEmphasisSpec& emphasis : spec.emphasis) {
        if (!node_index.contains(emphasis.target)) {
            return std::unexpected(fail(FlowFigureErrorCode::UnknownFlowNode, emphasis.target,
                                        "emphasis target does not exist"));
        }
        if (!valid_window(emphasis.window)) {
            return std::unexpected(
                fail(FlowFigureErrorCode::InvalidTiming, 0, "emphasis timing is invalid"));
        }
        content_end = std::max(content_end, emphasis.window.end);
    }

    // Edge reveals: explicit windows win; otherwise the earliest traversing leg, else stagger
    // in declaration order. All windows resolve before the Timeline is built, so the duration
    // below already covers every derived reveal.
    std::size_t stagger_index = 0;
    for (std::size_t e = 0; e < out.edges.size(); ++e) {
        CompiledEdge& edge = out.edges[e];
        if (!empty_window(edge.spec.reveal)) {
            if (!valid_window(edge.spec.reveal)) {
                return std::unexpected(fail(FlowFigureErrorCode::InvalidTiming, edge.spec.id,
                                            "edge reveal is invalid"));
            }
            edge.reveal_begin = edge.spec.reveal.begin;
            edge.reveal_end = edge.spec.reveal.end;
        } else {
            std::optional<PendingLeg> earliest;
            for (const auto& legs : pending_tasks) {
                for (const PendingLeg& leg : legs) {
                    if (leg.edge == e && (!earliest.has_value() || leg.depart < earliest->depart)) {
                        earliest = leg;
                    }
                }
            }
            if (earliest.has_value()) {
                edge.reveal_begin = earliest->depart;
                edge.reveal_end = earliest->arrive;
            } else {
                const double derived =
                    static_cast<double>(edge.length) / static_cast<double>(theme.task_speed);
                const double span = std::max(theme.reveal_min_seconds, derived);
                edge.reveal_begin = static_cast<double>(stagger_index++) * theme.reveal_stagger;
                edge.reveal_end = edge.reveal_begin + span;
            }
        }
        content_end = std::max(content_end, edge.reveal_end);
    }

    double duration = std::max(content_end + spec.hold, spec.duration);
    if (!(duration > 0.0)) {
        duration = 0.25;
    }
    anim::Timeline timeline(duration);
    for (CompiledEdge& edge : out.edges) {
        edge.reveal = timeline.add_track(anim::ScalarTrack{
            {edge.reveal_begin, edge.reveal_end}, 0.0, 1.0, edge.spec.reveal_easing});
    }

    out.tasks.reserve(spec.tasks.size());
    for (std::size_t task_i = 0; task_i < spec.tasks.size(); ++task_i) {
        CompiledTask task;
        task.spec = spec.tasks[task_i];
        task.begin = task.spec.start;
        double finish = task.spec.start;
        for (const PendingLeg& pending : pending_tasks[task_i]) {
            CompiledTaskLeg leg;
            leg.edge = pending.edge;
            leg.depart = pending.depart;
            leg.arrive = pending.arrive;
            leg.progress = timeline.add_track(
                anim::ScalarTrack{{pending.depart, pending.arrive}, 0.0, 1.0, pending.easing});
            finish = std::max(finish, pending.arrive);
            task.legs.push_back(leg);
        }
        // The final step's hold ends the task (its depart time with no following leg).
        if (!task.spec.steps.empty()) {
            double t = task.spec.start;
            for (std::size_t i = 0; i < task.spec.steps.size(); ++i) {
                t += task.spec.steps[i].hold;
                if (i < pending_tasks[task_i].size()) {
                    t = pending_tasks[task_i][i].arrive;
                }
            }
            finish = t;
        }
        task.finish = finish;
        out.tasks.push_back(std::move(task));
    }
    out.timeline = std::move(timeline);
    out.content_end = content_end;

    // Labels and cues are measured once here so paint never allocates or re-measures.
    measure_labels_and_cues(out, spec, node_index, options);
    out.emphasis = spec.emphasis;
    return out;
}

} // namespace tessera::ui::figure

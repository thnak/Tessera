// SPDX-License-Identifier: MIT

#include "tessera/ui/figure/flow_figure_painter.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace tessera::ui::figure {
namespace {

using rendering::path::PointF;

rhi::Color with_opacity(rhi::Color color, float opacity) noexcept {
    color.a = std::clamp(color.a * opacity, 0.0F, 1.0F);
    return color;
}

bool finite(PointF point) noexcept {
    return std::isfinite(point.x) && std::isfinite(point.y);
}

bool same_point(PointF lhs, PointF rhs) noexcept {
    return lhs.x == rhs.x && lhs.y == rhs.y;
}

// Intersection of two rects, empty when they do not overlap. Segment stamps and task dots can
// reach past the figure's border box; clipping keeps neighbour pixels out of the paint cache and
// skips stamps that wholly miss the box.
rhi::Rect intersect(rhi::Rect lhs, rhi::Rect rhs) noexcept {
    const float left = std::max(lhs.x, rhs.x);
    const float top = std::max(lhs.y, rhs.y);
    const float right = std::min(lhs.right(), rhs.right());
    const float bottom = std::min(lhs.bottom(), rhs.bottom());
    if (right <= left || bottom <= top) {
        return {};
    }
    return {left, top, right - left, bottom - top};
}

PointF centre(const rhi::Rect& rect) noexcept {
    return {rect.x + rect.width * 0.5F, rect.y + rect.height * 0.5F};
}

// Whether a stamp at absolute (already slot-scaled) distance `d` along its edge is inside an
// "on" run. A non-positive leg means solid strokes, the historical behaviour.
bool dash_on_at(float dash_on, float dash_off, float d) noexcept {
    if (!(dash_on > 0.0F) || !(dash_off > 0.0F)) {
        return true;
    }
    return std::fmod(d, dash_on + dash_off) < dash_on;
}

// Stamp a short segment as overlapping square stamps, the same approach the simple motion host
// uses: steps of one pixel keep orthogonal/curved routes continuous without a stroke primitive.
// `travelled` is the figure-local distance already walked along this edge before `from`, so a
// dash phase continues across segment joins instead of restarting at each one.
void draw_segment(paint::PaintSink& sink, PointF from, PointF to, const rhi::Rect& origin,
                  float scale, rhi::Color color, float stroke_width, float dash_on, float dash_off,
                  float travelled) noexcept {
    const float half = std::max(0.5F, stroke_width * 0.5F);
    const float x0 = origin.x + from.x * scale;
    const float y0 = origin.y + from.y * scale;
    const float x1 = origin.x + to.x * scale;
    const float y1 = origin.y + to.y * scale;
    const float seg_len = std::hypot(to.x - from.x, to.y - from.y);
    const float steps = std::max({1.0F, std::abs(x1 - x0), std::abs(y1 - y0)});
    const int count = static_cast<int>(std::ceil(steps));
    for (int i = 0; i <= count; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(count);
        if (!dash_on_at(dash_on, dash_off, (travelled + t * seg_len) * scale)) {
            continue;
        }
        const rhi::Rect stamp = intersect(
            {x0 + (x1 - x0) * t - half, y0 + (y1 - y0) * t - half, half * 2.0F, half * 2.0F},
            origin);
        if (stamp.width > 0.0F && stamp.height > 0.0F) {
            sink.fill_rect(stamp, color);
        }
    }
}

// Draws the revealed prefix correctly by walking cumulative lengths point by point. The flat
// polyline is dense (MotionPath flattening), so a per-point walk stays allocation-free.
void draw_prefix_walk(paint::PaintSink& sink, const CompiledEdge& edge, double progress,
                      const rhi::Rect& origin, float scale, rhi::Color color,
                      float stroke_width) noexcept {
    const float dash_on = edge.spec.dash_on * scale;
    const float dash_off = edge.spec.dash_off * scale;
    const float target = static_cast<float>(std::clamp(progress, 0.0, 1.0)) * edge.length;
    float travelled = 0.0F;
    for (const auto& subpath : edge.flat) {
        for (std::size_t i = 1; i < subpath.size(); ++i) {
            const PointF a = subpath[i - 1];
            const PointF b = subpath[i];
            const float seg_len = std::hypot(b.x - a.x, b.y - a.y);
            if (travelled + seg_len <= target) {
                draw_segment(sink, a, b, origin, scale, color, stroke_width, dash_on, dash_off,
                             travelled);
                travelled += seg_len;
            } else {
                const float local = seg_len > 0.0F ? (target - travelled) / seg_len : 0.0F;
                const PointF end{a.x + (b.x - a.x) * local, a.y + (b.y - a.y) * local};
                if (local > 0.0F) {
                    draw_segment(sink, a, end, origin, scale, color, stroke_width, dash_on,
                                 dash_off, travelled);
                }
                return;
            }
        }
    }
}

void draw_full(paint::PaintSink& sink, const CompiledEdge& edge, const rhi::Rect& origin,
               float scale, rhi::Color color, float stroke_width) noexcept {
    const float dash_on = edge.spec.dash_on * scale;
    const float dash_off = edge.spec.dash_off * scale;
    float travelled = 0.0F;
    for (const auto& subpath : edge.flat) {
        for (std::size_t i = 1; i < subpath.size(); ++i) {
            draw_segment(sink, subpath[i - 1], subpath[i], origin, scale, color, stroke_width,
                         dash_on, dash_off, travelled);
            travelled +=
                std::hypot(subpath[i].x - subpath[i - 1].x, subpath[i].y - subpath[i - 1].y);
        }
    }
}

double emphasis_alpha(const animation::Timeline& timeline, const FlowEmphasisSpec& spec) noexcept {
    return animation::segment(timeline.time(), spec.window.begin, spec.window.end);
}

bool same_values(const std::vector<double>& lhs, const std::vector<double>& rhs) noexcept {
    if (lhs.size() != rhs.size()) {
        return false;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        if (lhs[i] != rhs[i]) {
            return false;
        }
    }
    return true;
}

} // namespace

bool FlowFigureFrameState::matches(const FlowFigureFrameState& other) const noexcept {
    if (task_points.size() != other.task_points.size()) {
        return false;
    }
    for (std::size_t i = 0; i < task_points.size(); ++i) {
        if (!same_point(task_points[i], other.task_points[i])) {
            return false;
        }
    }
    return same_values(reveals, other.reveals) && same_values(cue_alpha, other.cue_alpha) &&
           same_values(emphasis_alpha, other.emphasis_alpha);
}

PointF flow_task_point(const CompiledFlowFigure& figure, const CompiledTask& task,
                       const animation::Timeline& timeline) noexcept {
    const double t = timeline.time();
    if (task.legs.empty()) {
        // Single-step (or edgeless) task: sit at its (only) step's node centre.
        if (!task.spec.steps.empty()) {
            for (const FlowNodeSpec& node : figure.nodes) {
                if (node.id == task.spec.steps.front().at) {
                    return centre(node.box);
                }
            }
        }
        return {0.0F, 0.0F};
    }
    // Before the first departure the dot sinks at the first step's node.
    if (t < task.legs.front().depart) {
        for (const FlowNodeSpec& node : figure.nodes) {
            if (node.id == task.spec.steps.front().at) {
                return centre(node.box);
            }
        }
        return {0.0F, 0.0F};
    }
    for (const CompiledTaskLeg& leg : task.legs) {
        if (t < leg.arrive) {
            const CompiledEdge& edge = figure.edges[leg.edge];
            const double progress = timeline.sample(leg.progress);
            return edge.path.point_at(static_cast<float>(std::clamp(progress, 0.0, 1.0)));
        }
    }
    // After the last arrival the dot rests at the final step's node.
    if (!task.spec.steps.empty()) {
        for (const FlowNodeSpec& node : figure.nodes) {
            if (node.id == task.spec.steps.back().at) {
                return centre(node.box);
            }
        }
    }
    const CompiledEdge& last_edge = figure.edges[task.legs.back().edge];
    return last_edge.path.point_at(1.0F);
}

FlowFigureFrameState flow_figure_sample_state(const CompiledFlowFigure& figure,
                                              const animation::Timeline& timeline) noexcept {
    FlowFigureFrameState state;
    state.task_points.reserve(figure.tasks.size());
    for (const CompiledTask& task : figure.tasks) {
        state.task_points.push_back(flow_task_point(figure, task, timeline));
    }
    state.reveals.reserve(figure.edges.size());
    for (const CompiledEdge& edge : figure.edges) {
        state.reveals.push_back(timeline.sample(edge.reveal));
    }
    state.cue_alpha.reserve(figure.cues.size());
    for (const CompiledCue& cue : figure.cues) {
        state.cue_alpha.push_back(animation::fade(timeline.time(), cue.spec.window.begin,
                                                  cue.spec.window.end, cue.spec.fade_in,
                                                  cue.spec.fade_out));
    }
    state.emphasis_alpha.reserve(figure.emphasis.size());
    for (const FlowEmphasisSpec& spec : figure.emphasis) {
        state.emphasis_alpha.push_back(emphasis_alpha(timeline, spec));
    }
    return state;
}

void paint_flow_figure(const CompiledFlowFigure& figure, const animation::Timeline& timeline,
                       const rhi::Rect& border_box, float opacity, paint::PaintSink& sink,
                       FlowFigurePaintOptions options) {
    const float alpha = std::clamp(opacity, 0.0F, 1.0F);
    if (alpha <= 0.0F || border_box.width <= 0.0F || border_box.height <= 0.0F) {
        return;
    }
    const FlowFigureTheme& theme = figure.theme;

    // The figure-local -> slot mapping (slice 15): `place` transforms a figure-local rect, and
    // `origin` carries just the offset the edge stamps add. With fit None both are the identity
    // over border_box, bit-identical to the historical 1:1 paint (the goldens pin that).
    const FlowFigureViewTransform view =
        flow_figure_view_transform(figure, border_box, options.fit);
    const float scale = view.scale;
    const rhi::Rect origin{view.origin.x, view.origin.y, border_box.width, border_box.height};
    const auto place = [&](const rhi::Rect& local) {
        return rhi::Rect{origin.x + local.x * scale, origin.y + local.y * scale,
                         local.width * scale, local.height * scale};
    };

    // 1. Edge tracks (the full route, muted) then revealed prefixes (active colour).
    for (const CompiledEdge& edge : figure.edges) {
        const float width = (edge.spec.width > 0.0F ? edge.spec.width : theme.edge_width) * scale;
        const rhi::Color track = edge.spec.color.has_value() ? *edge.spec.color : theme.edge_track;
        draw_full(sink, edge, origin, scale, with_opacity(track, alpha), width);
    }
    for (const CompiledEdge& edge : figure.edges) {
        const double progress = timeline.sample(edge.reveal);
        if (progress > 0.0) {
            const float width =
                (edge.spec.width > 0.0F ? edge.spec.width : theme.edge_width) * scale;
            const rhi::Color active =
                edge.spec.color.has_value() ? *edge.spec.color : theme.edge_active;
            draw_prefix_walk(sink, edge, progress, origin, scale, with_opacity(active, alpha),
                             width);
        }
    }

    // 2. Node fills and borders.
    for (const FlowNodeSpec& node : figure.nodes) {
        const rhi::Rect rect = place(node.box);
        const float radius =
            (node.corner_radius.has_value() ? *node.corner_radius : theme.node_radius) * scale;
        const rhi::Color fill = node.fill.has_value() ? *node.fill : theme.node_fill;
        if (node.gradient_fill.has_value() && !node.gradient_fill->stops.empty()) {
            // The gradient replaces the solid fill inside the same rounded clip the border
            // uses; stop alphas get the node opacity exactly like a solid colour would.
            const FlowGradientFill& gradient = *node.gradient_fill;
            paint::RoundedClip clip;
            clip.rect = rect;
            const float r = std::max(0.0F, radius);
            clip.top_left = clip.top_right = clip.bottom_right = clip.bottom_left = r;
            const std::size_t count = std::min(gradient.stops.size(), paint::kMaxDrawStops);
            if (gradient.shape == FlowGradientShape::Linear) {
                paint::GradientDraw draw;
                draw.rect = rect;
                draw.clip = clip;
                draw.angle_degrees = gradient.angle_degrees;
                for (std::size_t i = 0; i < count; ++i) {
                    draw.stops[i] = {gradient.stops[i].offset,
                                     with_opacity(gradient.stops[i].color, alpha)};
                }
                draw.stop_count = count;
                sink.fill_linear_gradient(draw);
            } else {
                paint::RadialGradientDraw draw;
                draw.rect = rect;
                draw.clip = clip;
                draw.center_x = rect.x + gradient.center_x * rect.width;
                draw.center_y = rect.y + gradient.center_y * rect.height;
                draw.radius_x = gradient.radius_x * rect.width;
                draw.radius_y = gradient.radius_y * rect.height;
                for (std::size_t i = 0; i < count; ++i) {
                    draw.stops[i] = {gradient.stops[i].offset,
                                     with_opacity(gradient.stops[i].color, alpha)};
                }
                draw.stop_count = count;
                sink.fill_radial_gradient(draw);
            }
        } else {
            sink.fill_rounded_rect(rect, with_opacity(fill, alpha), std::max(0.0F, radius));
        }
        // Pattern fill (slice 17): the asset tiles the node box in square cells; edge cells
        // carry the matching uv sub-rect so they clip instead of stretching. Cells start at the
        // box's top-left, so a pattern is anchored to the node, not the figure.
        if (!node.pattern_asset.empty() && node.pattern_size > 0.0F && rect.width > 0.0F &&
            rect.height > 0.0F) {
            const float tile = node.pattern_size * scale;
            const rhi::Color tint = with_opacity(rhi::Color{1.0F, 1.0F, 1.0F, 1.0F}, alpha);
            for (float cy = rect.y; cy < rect.bottom(); cy += tile) {
                const float cell_h = std::min(tile, rect.bottom() - cy);
                for (float cx = rect.x; cx < rect.right(); cx += tile) {
                    const float cell_w = std::min(tile, rect.right() - cx);
                    paint::ImageDraw draw;
                    draw.rect = {cx, cy, cell_w, cell_h};
                    draw.asset = node.pattern_asset;
                    draw.tint = tint;
                    // Each cell is one copy of the asset; a clipped edge cell samples the
                    // matching leading portion, so uv always starts at the asset origin.
                    draw.uv = rhi::Rect{0.0F, 0.0F, cell_w / tile, cell_h / tile};
                    sink.draw_image(draw);
                }
            }
        }
        // Media payloads sit in the node box under its border and label: the fill is their
        // backdrop, and a missing/corrupt asset is the sink's silent no-op, like scene images.
        if (!node.image_asset.empty()) {
            paint::ImageDraw draw;
            draw.rect = rect;
            draw.asset = node.image_asset;
            draw.tint = with_opacity(rhi::Color{1.0F, 1.0F, 1.0F, 1.0F}, alpha);
            sink.draw_image(draw);
        }
        if (!node.vector_asset.empty()) {
            paint::VectorDraw draw;
            draw.rect = rect;
            draw.asset = node.vector_asset;
            draw.tint = with_opacity(rhi::Color{1.0F, 1.0F, 1.0F, 1.0F}, alpha);
            sink.draw_vector(draw);
        }
        if (options.chart.paint != nullptr) {
            options.chart.paint(options.chart.user, node.id, rect, alpha, sink);
        }
        const rhi::Color border = node.border.has_value() ? *node.border : theme.node_border;
        if (theme.node_border_width > 0.0F) {
            sink.fill_rounded_ring(rect, with_opacity(border, alpha), std::max(0.0F, radius),
                                   theme.node_border_width * scale);
        }
    }

    // 3. Node labels (measured at build; the run rect is figure-local).
    if (options.paint_text) {
        for (const CompiledLabel& label : figure.node_labels) {
            if (label.text.empty()) {
                continue;
            }
            paint::TextDraw run;
            run.rect = place(label.rect);
            run.text = label.text;
            run.font_size = label.font_size * scale;
            run.color = with_opacity(label.color, alpha);
            sink.draw_text(run);
        }
    }

    // 4. Emphasis: highlight ring/box pulse or expanding ring, keyed to its window alpha.
    if (options.paint_emphasis) {
        for (const FlowEmphasisSpec& spec : figure.emphasis) {
            const double a = emphasis_alpha(timeline, spec);
            if (a <= 0.0) {
                continue;
            }
            const FlowNodeSpec* target = nullptr;
            for (const FlowNodeSpec& node : figure.nodes) {
                if (node.id == spec.target) {
                    target = &node;
                    break;
                }
            }
            if (target == nullptr) {
                continue;
            }
            const rhi::Rect rect = place(target->box);
            const float width = (spec.width > 0.0F ? spec.width : theme.emphasis_width) * scale;
            const rhi::Color base = spec.color.has_value() ? *spec.color : theme.highlight;
            const float eased = static_cast<float>(a);
            if (spec.kind == FlowEmphasisKind::Highlight) {
                sink.fill_rounded_ring(rect, with_opacity(base, alpha * eased),
                                       std::max(0.0F, theme.node_radius * scale), width);
            } else {
                // Ring grows outward as the window progresses, fading as it expands.
                const float grow = width * 2.0F + eased * 8.0F * scale;
                const rhi::Rect ring{rect.x - grow, rect.y - grow, rect.width + grow * 2.0F,
                                     rect.height + grow * 2.0F};
                sink.fill_rounded_ring(ring, with_opacity(base, alpha * (1.0F - eased * 0.5F)),
                                       std::max(0.0F, theme.node_radius * scale + grow), width);
            }
        }
    }

    // 4b. Hover ring (slice 22): a static Highlight ring on the hovered node, independent of
    // the timeline emphasis windows above (`paint_emphasis` gates only the latter).
    if (options.hover_node != kNoFlowNode) {
        for (const FlowNodeSpec& node : figure.nodes) {
            if (node.id != options.hover_node) {
                continue;
            }
            sink.fill_rounded_ring(place(node.box), with_opacity(theme.highlight, alpha),
                                   std::max(0.0F, theme.node_radius * scale),
                                   theme.emphasis_width * scale);
            break;
        }
    }

    // 5. Task dots on top of nodes/edges, each label riding beside its dot.
    for (std::size_t task_index = 0; task_index < figure.tasks.size(); ++task_index) {
        const CompiledTask& task = figure.tasks[task_index];
        const PointF point = flow_task_point(figure, task, timeline);
        if (!finite(point)) {
            continue;
        }
        const float radius =
            (task.spec.radius > 0.0F ? task.spec.radius : theme.task_radius) * scale;
        const rhi::Color color = task.spec.color.has_value() ? *task.spec.color : theme.task;
        const float px = origin.x + point.x * scale;
        const float py = origin.y + point.y * scale;
        const rhi::Rect dot =
            intersect({px - radius, py - radius, radius * 2.0F, radius * 2.0F}, border_box);
        if (dot.width > 0.0F && dot.height > 0.0F) {
            sink.fill_rect(dot, with_opacity(color, alpha));
        }
        if (options.paint_text && task_index < figure.task_labels.size()) {
            const CompiledLabel& label = figure.task_labels[task_index];
            if (!label.text.empty() && label.rect.width > 0.0F && label.rect.height > 0.0F) {
                // Right of the dot by default; flip to the left when the right edge would
                // leave the figure (a long label at the last node).
                constexpr float kGap = 4.0F;
                // The flip test stays in figure-local space against the intrinsic width (the
                // slot's are scaled), then the run rect goes through `place` like every label.
                // A zero intrinsic width has no figure-local right edge; the slot width is the
                // fallback that keeps the historical fit-None behaviour.
                const float local_width = figure.size.width > 0U
                                              ? static_cast<float>(figure.size.width)
                                              : border_box.width;
                float lx = point.x + radius / scale + kGap;
                if (lx + label.rect.width > local_width &&
                    point.x - radius / scale - kGap - label.rect.width >= 0.0F) {
                    lx = point.x - radius / scale - kGap - label.rect.width;
                }
                const float ly = point.y - label.rect.height * 0.5F;
                const rhi::Rect run_rect =
                    intersect(place({lx, ly, label.rect.width, label.rect.height}), border_box);
                if (run_rect.width > 0.0F && run_rect.height > 0.0F) {
                    paint::TextDraw run;
                    run.rect = run_rect;
                    run.text = label.text;
                    run.font_size = label.font_size * scale;
                    run.color = with_opacity(label.color, alpha);
                    sink.draw_text(run);
                }
            }
        }
    }

    // 6. Cue bubbles last, so captions sit above dots and edges.
    if (options.paint_cues) {
        for (const CompiledCue& cue : figure.cues) {
            const double a =
                animation::fade(timeline.time(), cue.spec.window.begin, cue.spec.window.end,
                                cue.spec.fade_in, cue.spec.fade_out);
            if (a <= 0.0) {
                continue;
            }
            const float cue_alpha = static_cast<float>(a) * alpha;
            const rhi::Rect bubble = place(cue.bubble);
            sink.fill_rounded_rect(bubble, with_opacity(theme.cue_fill, cue_alpha),
                                   std::min(6.0F * scale, bubble.height * 0.5F));
            if (options.paint_text && !cue.text.text.empty()) {
                paint::TextDraw run;
                run.rect = place(cue.text.rect);
                run.text = cue.text.text;
                run.font_size = cue.text.font_size * scale;
                run.color = with_opacity(cue.text.color, cue_alpha);
                sink.draw_text(run);
            }
        }
    }
}

} // namespace tessera::ui::figure

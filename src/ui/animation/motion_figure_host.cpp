// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/motion_figure_host.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::animation {
namespace {

constexpr Dirty kRepaint = Dirty::Paint | Dirty::Render;

rendering::rhi::Color with_opacity(rendering::rhi::Color color, float opacity) noexcept {
    color.a = std::clamp(color.a * opacity, 0.0F, 1.0F);
    return color;
}

bool finite(rendering::path::PointF point) noexcept {
    return std::isfinite(point.x) && std::isfinite(point.y);
}

bool same_point(rendering::path::PointF lhs, rendering::path::PointF rhs) noexcept {
    return lhs.x == rhs.x && lhs.y == rhs.y;
}

// `rendered()` already folds in the programmatic visibility gate and CSS
// visibility:hidden/collapse, so it is the whole predicate. (Parking hides a node's
// *descendants*; a parked node still paints its own content slot.)
bool node_visible(const Node& node) noexcept {
    return node.rendered();
}

void draw_segment(paint::PaintSink& sink, rendering::path::PointF from, rendering::path::PointF to,
                  const rendering::rhi::Rect& box, rendering::rhi::Color color,
                  float stroke_width) noexcept {
    const float half = std::max(0.5F, stroke_width * 0.5F);
    const float x0 = box.x + from.x;
    const float y0 = box.y + from.y;
    const float x1 = box.x + to.x;
    const float y1 = box.y + to.y;
    const float steps = std::max({1.0F, std::abs(x1 - x0), std::abs(y1 - y0)});
    const int count = static_cast<int>(std::ceil(steps));
    for (int i = 0; i <= count; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(count);
        sink.fill_rect(
            {x0 + (x1 - x0) * t - half, y0 + (y1 - y0) * t - half, half * 2.0F, half * 2.0F},
            color);
    }
}

void draw_full(paint::PaintSink& sink,
               const std::vector<std::vector<rendering::path::PointF>>& polylines,
               const rendering::rhi::Rect& box, rendering::rhi::Color color,
               float stroke_width) noexcept {
    for (const auto& polyline : polylines) {
        for (std::size_t i = 1; i < polyline.size(); ++i) {
            if (finite(polyline[i - 1]) && finite(polyline[i])) {
                draw_segment(sink, polyline[i - 1], polyline[i], box, color, stroke_width);
            }
        }
    }
}

// Revealed prefix of the cached flattened route: walks cumulative lengths point by point,
// allocation-free, ending at the interpolated sample for `progress`.
void draw_prefix(paint::PaintSink& sink,
                 const std::vector<std::vector<rendering::path::PointF>>& polylines,
                 float path_length, float progress, const rendering::rhi::Rect& box,
                 rendering::rhi::Color color, float stroke_width) noexcept {
    const float target = std::clamp(progress, 0.0F, 1.0F) * path_length;
    float travelled = 0.0F;
    for (const auto& polyline : polylines) {
        for (std::size_t i = 1; i < polyline.size(); ++i) {
            const rendering::path::PointF a = polyline[i - 1];
            const rendering::path::PointF b = polyline[i];
            if (!finite(a) || !finite(b)) {
                continue;
            }
            const float seg_len = std::hypot(b.x - a.x, b.y - a.y);
            if (travelled + seg_len <= target) {
                draw_segment(sink, a, b, box, color, stroke_width);
                travelled += seg_len;
            } else {
                const float local = seg_len > 0.0F ? (target - travelled) / seg_len : 0.0F;
                if (local > 0.0F) {
                    draw_segment(sink, a, {a.x + (b.x - a.x) * local, a.y + (b.y - a.y) * local},
                                 box, color, stroke_width);
                }
                return;
            }
        }
    }
}

} // namespace

bool MotionFigureHost::attach(Node& node, Figure figure, TimelinePlayer& player) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&node](const Entry& entry) { return entry.node == &node; });
    if (found != entries_.end()) {
        return false;
    }
    Entry entry;
    entry.node = &node;
    entry.figure = std::move(figure);
    entry.player = &player;
    entry.flat_route = entry.figure.path.polyline_to(1.0F);
    entry.player->set_visible(node_visible(node));
    const Timeline& timeline = entry.player->timeline();
    entry.last_point = entry.figure.path.point_at(timeline, entry.figure.track, entry.figure.speed);
    entry.last_dash_progress = entry.figure.path.length() > 0.0F
                                   ? 1.0F - entry.figure.path.dash_offset_at(
                                                timeline, entry.figure.track, entry.figure.speed) /
                                                entry.figure.path.length()
                                   : 0.0F;
    entry.have_last = finite(entry.last_point);
    entries_.push_back(std::move(entry));
    node.mark_dirty(kRepaint);
    return true;
}

void MotionFigureHost::detach(const Node& node) {
    const auto found = std::find_if(entries_.begin(), entries_.end(),
                                    [&node](const Entry& entry) { return entry.node == &node; });
    if (found == entries_.end()) {
        return;
    }
    found->node->mark_dirty(kRepaint);
    entries_.erase(found);
}

bool MotionFigureHost::animating() const noexcept {
    for (const Entry& entry : entries_) {
        if (entry.node != nullptr && entry.player != nullptr && node_visible(*entry.node) &&
            entry.player->playing()) {
            return true;
        }
    }
    return false;
}

MotionFigureHostTick MotionFigureHost::tick(double dt) {
    MotionFigureHostTick result;
    for (Entry& entry : entries_) {
        entry.player->set_visible(node_visible(*entry.node));
        const double before = entry.player->timeline().time();
        const TimelineTickResult player_result = entry.player->tick(dt);
        const MotionPath& route = entry.figure.path;
        const Timeline& timeline = entry.player->timeline();
        const rendering::path::PointF point =
            route.point_at(timeline, entry.figure.track, entry.figure.speed);
        const float dash_progress =
            route.length() > 0.0F
                ? 1.0F - route.dash_offset_at(timeline, entry.figure.track, entry.figure.speed) /
                             route.length()
                : 0.0F;
        const bool moved = !entry.have_last || !same_point(entry.last_point, point);
        const bool revealed = dash_progress != entry.last_dash_progress;
        const bool advanced = entry.player->visible() && timeline.time() != before;
        if (advanced) {
            ++result.advanced;
        }
        if (player_result.finished) {
            ++result.finished;
        }
        if ((moved || revealed) || player_result.finished) {
            entry.node->mark_dirty(kRepaint);
            ++result.damaged;
        }
        entry.last_point = point;
        entry.last_dash_progress = dash_progress;
        entry.have_last = finite(point);
    }
    return result;
}

void MotionFigureHost::paint_node_content(const Node& node, const rendering::rhi::Rect& border_box,
                                          float opacity, paint::PaintSink& sink) const {
    if (!node_visible(node)) {
        return;
    }
    const Entry* entry = find(node);
    if (entry == nullptr || entry->player == nullptr) {
        return;
    }
    const Figure& figure = entry->figure;
    const float alpha = std::clamp(opacity, 0.0F, 1.0F);
    if (alpha <= 0.0F || border_box.width <= 0.0F || border_box.height <= 0.0F) {
        return;
    }
    const Timeline& timeline = entry->player->timeline();

    // The full route in the "next" color, then the revealed prefix and the dot on top. Both
    // polylines come from the attach-time flattened cache: paint allocates nothing.
    draw_full(sink, entry->flat_route, border_box, with_opacity(figure.next_color, alpha),
              figure.stroke_width);
    const float dash_progress =
        figure.path.length() > 0.0F
            ? 1.0F - figure.path.dash_offset_at(timeline, figure.track, figure.speed) /
                         figure.path.length()
            : 0.0F;
    draw_prefix(sink, entry->flat_route, figure.path.length(), dash_progress, border_box,
                with_opacity(figure.route_color, alpha), figure.stroke_width);

    const rendering::path::PointF dot = figure.path.point_at(timeline, figure.track, figure.speed);
    if (finite(dot)) {
        const float radius = std::max(0.0F, figure.dot_radius);
        sink.fill_rect({border_box.x + dot.x - radius, border_box.y + dot.y - radius, radius * 2.0F,
                        radius * 2.0F},
                       with_opacity(figure.dot_color, alpha));
    }
}

const MotionFigureHost::Entry* MotionFigureHost::find(const Node& node) const noexcept {
    for (const Entry& entry : entries_) {
        if (entry.node == &node) {
            return &entry;
        }
    }
    return nullptr;
}

} // namespace tessera::ui::animation

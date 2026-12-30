// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/motion_figure_host.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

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

// Intersection of two rects, empty when they do not overlap. A stamp can reach past the node's
// border box when a path overshoots it; clipping keeps neighbour pixels out of the paint cache
// and skips stamps that wholly miss the box.
rendering::rhi::Rect intersect(rendering::rhi::Rect lhs, rendering::rhi::Rect rhs) noexcept {
    const float left = std::max(lhs.x, rhs.x);
    const float top = std::max(lhs.y, rhs.y);
    const float right = std::min(lhs.right(), rhs.right());
    const float bottom = std::min(lhs.bottom(), rhs.bottom());
    if (right <= left || bottom <= top) {
        return {};
    }
    return {left, top, right - left, bottom - top};
}

// `rendered()` already folds in the programmatic visibility gate and CSS
// visibility:hidden/collapse. Parking hides a node's *descendants* without flagging them; a parked
// node still paints its own content slot.
bool node_visible(const Node& node) noexcept {
    for (const Node* up = node.parent(); up != nullptr; up = up->parent()) {
        if (up->parked()) {
            return false;
        }
    }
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
        const rendering::rhi::Rect stamp = intersect(
            {x0 + (x1 - x0) * t - half, y0 + (y1 - y0) * t - half, half * 2.0F, half * 2.0F}, box);
        if (stamp.width > 0.0F && stamp.height > 0.0F) {
            sink.fill_rect(stamp, color);
        }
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
    if (find(node) != nullptr) {
        return false;
    }
    entries_.push_back(make_entry(node, std::move(figure), player));
    node.mark_dirty(kRepaint);
    return true;
}

std::size_t MotionFigureHost::attach_many(Node& node, std::vector<Figure> figures,
                                          TimelinePlayer& player) {
    // A node owns either its existing figure(s) or this batch, never both: replacing is an
    // explicit detach, which is what keeps the damage and paint order unambiguous.
    if (figures.empty() || find(node) != nullptr) {
        return 0;
    }
    for (Figure& figure : figures) {
        entries_.push_back(make_entry(node, std::move(figure), player));
    }
    // One mark for the whole batch: the node repaints once, before its first frame.
    node.mark_dirty(kRepaint);
    return figures.size();
}

MotionFigureHost::Entry MotionFigureHost::make_entry(Node& node, Figure figure,
                                                     TimelinePlayer& player) const {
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
    return entry;
}

void MotionFigureHost::detach(const Node& node) {
    const Entry* found = find(node);
    if (found == nullptr) {
        return;
    }
    // Remember the node before the batch is erased (remove_if leaves the tail unspecified) and
    // mark it once: the area repaints once, not once per figure.
    Node* owner = found->node;
    const auto removed =
        std::remove_if(entries_.begin(), entries_.end(),
                       [&node](const Entry& entry) { return entry.node == &node; });
    entries_.erase(removed, entries_.end());
    owner->mark_dirty(kRepaint);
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

void MotionFigureHost::set_reduced_motion(bool enabled) {
    if (reduced_motion_ == enabled) {
        return;
    }
    reduced_motion_ = enabled;
    // A player can be shared by several figures on one node (attach_many). Re-seek it once, from
    // the first entry that names it, rather than once per figure.
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        TimelinePlayer* const player = entries_[i].player;
        if (player == nullptr) {
            continue;
        }
        bool seen = false;
        for (std::size_t j = 0; j < i; ++j) {
            if (entries_[j].player == player) {
                seen = true;
                break;
            }
        }
        if (!seen) {
            player->set_reduced_motion(enabled);
        }
    }
}

bool MotionFigureHost::advance(double dt_seconds) {
    (void)tick(dt_seconds);
    return animating();
}

MotionFigureHostTick MotionFigureHost::tick(double dt) {
    MotionFigureHostTick result;
    // A player may be shared by several figures on one node (attach_many). Tick each distinct
    // player exactly once, before sampling any figure, so N figures never advance one timeline
    // N times per host tick. The per-player result is kept in a tick-local map (pointer keyed,
    // stack sized by the host's own entry count) so the `finished` edge is reported once, for
    // the player that finished, rather than once per figure. Visibility is per player and is
    // synced from the first entry's node; entries sharing a player normally share the node.
    struct PlayerOutcome {
        TimelinePlayer* player;
        TimelineTickResult tick_result;
        bool advanced;
    };
    std::vector<PlayerOutcome> outcomes;
    outcomes.reserve(entries_.size());
    for (Entry& entry : entries_) {
        TimelinePlayer* player = entry.player;
        const bool seen =
            std::any_of(outcomes.begin(), outcomes.end(), [player](const PlayerOutcome& outcome) {
                return outcome.player == player;
            });
        if (seen) {
            continue;
        }
        player->set_visible(node_visible(*entry.node));
        const double before = player->timeline().time();
        const TimelineTickResult player_result = player->tick(dt);
        const bool advanced = player->visible() && player->timeline().time() != before;
        outcomes.push_back(PlayerOutcome{player, player_result, advanced});
        if (advanced) {
            ++result.advanced;
        }
        if (player_result.finished) {
            ++result.finished;
        }
    }
    const auto outcome_for = [&outcomes](TimelinePlayer* player) -> const PlayerOutcome* {
        for (const PlayerOutcome& outcome : outcomes) {
            if (outcome.player == player) {
                return &outcome;
            }
        }
        return nullptr;
    };
    for (Entry& entry : entries_) {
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
        const PlayerOutcome* outcome = outcome_for(entry.player);
        const bool finished = outcome != nullptr && outcome->tick_result.finished;
        if (moved || revealed || finished) {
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
    const float alpha = std::clamp(opacity, 0.0F, 1.0F);
    if (alpha <= 0.0F || border_box.width <= 0.0F || border_box.height <= 0.0F) {
        return;
    }

    // Every entry attached to this node draws, in attach order, so a batch layers like ordinary
    // content. The full route in the "next" color, then the revealed prefix and the dot on top;
    // all polylines come from the attach-time flattened cache, so paint allocates nothing.
    for (const Entry& entry : entries_) {
        if (entry.node != &node || entry.player == nullptr) {
            continue;
        }
        const Figure& figure = entry.figure;
        const Timeline& timeline = entry.player->timeline();
        draw_full(sink, entry.flat_route, border_box, with_opacity(figure.next_color, alpha),
                  figure.stroke_width);
        const float dash_progress =
            figure.path.length() > 0.0F
                ? 1.0F - figure.path.dash_offset_at(timeline, figure.track, figure.speed) /
                             figure.path.length()
                : 0.0F;
        draw_prefix(sink, entry.flat_route, figure.path.length(), dash_progress, border_box,
                    with_opacity(figure.route_color, alpha), figure.stroke_width);

        const rendering::path::PointF dot =
            figure.path.point_at(timeline, figure.track, figure.speed);
        if (finite(dot)) {
            const float radius = std::max(0.0F, figure.dot_radius);
            const rendering::rhi::Rect dot_rect =
                intersect({border_box.x + dot.x - radius, border_box.y + dot.y - radius,
                           radius * 2.0F, radius * 2.0F},
                          border_box);
            if (dot_rect.width > 0.0F && dot_rect.height > 0.0F) {
                sink.fill_rect(dot_rect, with_opacity(figure.dot_color, alpha));
            }
        }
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

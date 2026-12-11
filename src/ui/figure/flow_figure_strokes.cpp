// SPDX-License-Identifier: MIT

// Edge stroke stamping (ADR-135): tracks and revealed prefixes are drawn as overlapping
// square stamps along the flattened route, with optional dash runs. Split out of
// flow_figure_paint.cpp so the painter stays under the size limit; the walk is allocation-free
// and paints nothing outside the slot (stamps are intersected with the origin rect).

#include "flow_figure_internal.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::figure {

namespace rhi = tessera::rendering::rhi;

using rendering::path::PointF;

rendering::rhi::Rect intersect_rects(rendering::rhi::Rect lhs, rendering::rhi::Rect rhs) noexcept {
    const float left = std::max(lhs.x, rhs.x);
    const float top = std::max(lhs.y, rhs.y);
    const float right = std::min(lhs.right(), rhs.right());
    const float bottom = std::min(lhs.bottom(), rhs.bottom());
    if (right <= left || bottom <= top) {
        return {};
    }
    return {left, top, right - left, bottom - top};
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
        const rhi::Rect stamp = intersect_rects(
            {x0 + (x1 - x0) * t - half, y0 + (y1 - y0) * t - half, half * 2.0F, half * 2.0F},
            origin);
        if (stamp.width > 0.0F && stamp.height > 0.0F) {
            sink.fill_rect(stamp, color);
        }
    }
}

// Draws the revealed prefix correctly by walking cumulative lengths point by point. The flat
// polyline is dense (MotionPath flattening), so a per-point walk stays allocation-free.
void draw_flow_edge_prefix(paint::PaintSink& sink, const CompiledEdge& edge, double progress,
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

void draw_flow_edge_full(paint::PaintSink& sink, const CompiledEdge& edge, const rhi::Rect& origin,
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

} // namespace tessera::ui::figure

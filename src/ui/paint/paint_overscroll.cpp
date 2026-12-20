// SPDX-License-Identifier: MIT

#include "paint_overscroll.hpp"
#include "paint_scrollbar.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"

#include <cmath>

namespace tessera::ui::paint::detail {
namespace {

// Scales one axis about `pivot` (in the container's box space); the other axis is untouched.
rhi::Mat3 scale_about(bool vertical, float pivot, float factor) {
    return vertical ? rhi::Mat3::translation(0.0f, pivot) * rhi::Mat3::scale(1.0f, factor) *
                          rhi::Mat3::translation(0.0f, -pivot)
                    : rhi::Mat3::translation(pivot, 0.0f) * rhi::Mat3::scale(factor, 1.0f) *
                          rhi::Mat3::translation(-pivot, 0.0f);
}

} // namespace

bool overscrolled(const Node& node) {
    if (!node.scrollable_x() && !node.scrollable_y()) {
        return false;
    }
    if (node.overscroll_effect() == OverscrollEffect::Glow) {
        return false;
    }
    const ScrollMotion motion = node.scroll_motion();
    return motion.stretch[0] != 0.0f || motion.stretch[1] != 0.0f;
}

bool zoomed(const Node& node) {
    return node.zoom() != 1.0f;
}

rhi::Mat3 scroll_content_matrix(const Node& node) {
    const rhi::Mat3 offset = rhi::Mat3::translation(-node.scroll_x(), -node.scroll_y());
    const float zoom = node.zoom();
    // The scale is about the content origin, inside the offset: content p paints at p * zoom -
    // scroll. At scale 1 the extra product is skipped so a plain container stays byte-identical.
    const rhi::Mat3 content = zoom == 1.0f ? offset : offset * rhi::Mat3::scale(zoom, zoom);
    if (!overscrolled(node)) {
        return content; // a plain or resting node: no stretch to apply
    }
    const ScrollMotion motion = node.scroll_motion();
    const bool bounce = node.overscroll_effect() == OverscrollEffect::Bounce;
    rhi::Mat3 overscroll = rhi::Mat3::identity();
    for (int axis = 0; axis < 2; ++axis) {
        const bool vertical = axis == 1;
        const float visual = motion.stretch[axis];
        const float extent = vertical ? scrollport_height(node) : scrollport_width(node);
        if (visual == 0.0f || !(extent > 0.0f)) {
            continue;
        }
        if (bounce) {
            overscroll = (vertical ? rhi::Mat3::translation(0.0f, -visual)
                                   : rhi::Mat3::translation(-visual, 0.0f)) *
                         overscroll;
            continue;
        }
        // Past the end the end edge is the pivot; past the start, the start edge.
        const float start = vertical ? node.scrollport_top() : node.scrollport_left();
        const float pivot = visual > 0.0f ? start + extent : start;
        overscroll = scale_about(vertical, pivot, 1.0f + std::abs(visual) / extent) * overscroll;
    }
    return overscroll * content;
}

ContentFrame open_content_frame(const Node& node, const rhi::Mat3& content_world,
                                const Frame& outer, PaintSink& sink, PaintStats& stats) {
    ContentFrame content{outer, false};
    // A zoomed subtree needs the frame even without an overscroll: its matrix carries a scale, so
    // the children's geometry cannot be expressed as plain world rects.
    if ((!overscrolled(node) && !zoomed(node)) || !sink.supports_transform()) {
        return content;
    }
    Frame opened;
    if (!content_world.try_inverse(opened.inverse)) {
        return content;
    }
    opened.active = true;
    opened.world = content_world;
    sink.push_transform(outer.active ? outer.inverse * content_world : content_world);
    ++stats.transforms;
    content.frame = opened;
    content.pushed = true;
    return content;
}

void close_content_frame(const ContentFrame& content, PaintSink& sink) {
    if (content.pushed) {
        sink.pop_transform();
    }
}

namespace {

// The glow is neutral grey like the thumb, so it reads on a light and on a dark surface.
constexpr float kGlowAlpha = 0.32f;
constexpr float kGlowDepth = 24.0f; // px at full pull; the spec's glow_radius_px

void glow_band(const rhi::Rect& band, float angle, bool edge_first, float alpha, PaintSink& sink,
               PaintStats& stats) {
    GradientDraw draw;
    draw.rect = band;
    draw.clip = RoundedClip{band, 0.0f, 0.0f, 0.0f, 0.0f};
    draw.angle_degrees = angle;
    const rhi::Color solid{0.5f, 0.5f, 0.5f, alpha};
    const rhi::Color clear{0.5f, 0.5f, 0.5f, 0.0f};
    draw.stops[0] = {0.0f, edge_first ? solid : clear};
    draw.stops[1] = {1.0f, edge_first ? clear : solid};
    draw.stop_count = 2;
    sink.fill_linear_gradient(draw);
    ++stats.gradients;
}

} // namespace

void paint_scroll_overlays(const Node& node, const rhi::Rect& rect, float opacity, PaintSink& sink,
                           PaintStats& stats) {
    paint_overscroll_glow(node, rect, opacity, sink, stats);
    paint_scrollbars(node, rect, opacity, sink, stats);
}

void paint_overscroll_glow(const Node& node, const rhi::Rect& rect, float opacity, PaintSink& sink,
                           PaintStats& stats) {
    if ((!node.scrollable_x() && !node.scrollable_y()) ||
        node.overscroll_effect() != OverscrollEffect::Glow) {
        return;
    }
    const ScrollMotion motion = node.scroll_motion();
    for (int axis = 0; axis < 2; ++axis) {
        const bool vertical = axis == 1;
        const float visual = motion.stretch[axis];
        const float extent = vertical ? scrollport_height(node) : scrollport_width(node);
        const float limit = overscroll_limit(extent);
        if (visual == 0.0f || !(limit > 0.0f)) {
            continue;
        }
        const float pull = std::min(1.0f, std::abs(visual) / limit);
        const float depth = std::min(extent, kGlowDepth * (0.5f + 0.5f * pull));
        const bool at_end = visual > 0.0f;
        const float left = rect.x + node.scrollport_left();
        const float top = rect.y + node.scrollport_top();
        rhi::Rect band;
        float angle;
        if (vertical) {
            band = {left, at_end ? top + extent - depth : top, scrollport_width(node), depth};
            angle = 180.0f; // top to bottom
        } else {
            band = {at_end ? left + extent - depth : left, top, depth, scrollport_height(node)};
            angle = 90.0f; // left to right
        }
        // The colour sits on the pulled edge: last for the end of the box, first for the start.
        glow_band(band, angle, !at_end, kGlowAlpha * pull * opacity, sink, stats);
    }
}

} // namespace tessera::ui::paint::detail

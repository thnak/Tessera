// SPDX-License-Identifier: MIT
//
// The glass backdrop and the box visuals of one node (split out of paint_pass.cpp).

#include "paint_background_clip.hpp"
#include "paint_box.hpp"
#include "paint_node_parts.hpp"
#include "paint_properties.hpp"
#include "paint_shadow.hpp"
#include "paint_table_borders.hpp"

#include <algorithm>
#include <optional>

namespace tessera::ui::paint::detail {

// Glass backdrop (docs/specs/glass-v1.md sections 2, 3 and 5): emitted before the node's own box
// visuals, because what is behind the node at this point in paint order is exactly its backdrop.
// High contrast ignores `backdrop-filter` entirely (section 3.5), so the stylesheet's opaque
// fallback stays visible. The sigma is clamped here, where the configured `glassMaxBlurRadius` is
// known, and the opacity is folded into the composite: with straight-alpha source-over over the
// same region, `opacity * blurred + (1 - opacity) * original` is the correct translucent result.
void paint_backdrop(const style::ComputedStyle& style, const rhi::Rect& rect, const Frame& frame,
                    float opacity, const PaintContext& context, PaintSink& sink,
                    PaintStats& stats) {
    if (context.high_contrast || rect.width <= 0.0f || rect.height <= 0.0f || opacity <= 0.0f) {
        return;
    }
    const std::optional<style::BackdropFilter> filter = backdrop_filter_value(style);
    if (!filter.has_value()) {
        return;
    }
    const float sigma = rendering::gpu::clamp_glass_sigma(filter->blur_sigma, context.glass);

    // The backdrop copy is emitted in the node's local frame and the compositor tests its rounded
    // clip in device space, so a transformed node maps the clip through the frame exactly like the
    // gradient path does (issue #1885). A rotation or skew that a rounded rect cannot represent
    // keeps the effect with square corners instead of dropping it.
    RoundedClip clip = corner_clip(style, rect);
    if (frame.active) {
        if (const std::optional<RoundedClip> mapped = device_clip(clip, frame);
            mapped.has_value()) {
            clip = *mapped;
        } else {
            clip.top_left = 0.0f;
            clip.top_right = 0.0f;
            clip.bottom_right = 0.0f;
            clip.bottom_left = 0.0f;
        }
    }

    BackdropDraw draw;
    draw.rect = rect;
    draw.clip = clip;
    draw.sigma = sigma;
    draw.opacity = std::clamp(opacity, 0.0f, 1.0f);
    draw.saturate = filter->saturate;
    draw.brightness = filter->brightness;
    draw.contrast = filter->contrast;
    sink.draw_backdrop(draw);
    ++stats.backdrops;
}

// The node's own box visuals in paint order: background, gradient, border, then the inset shadows.
// CSS paints an inset shadow above the background and below the content (CSS Backgrounds 3 section
// 7.1.1), which is why the outer shadows are emitted before this call and the inset ones inside it.
bool paint_box_and_border(const Node& node, const style::ComputedStyle& style,
                          const rhi::Rect& rect, const Frame& frame, float opacity,
                          const rhi::Color& current, float device_scale, PaintSink& sink,
                          PaintStats& stats, bool reduce_effects,
                          BackgroundLayerCache* const layer_cache, const rhi::Rect* cull) {
    bool trimmed = false;
    // A `background-clip: text` node's background was already painted, clipped to its glyphs.
    if (!parsed_paint_style(style).background_clip_text) {
        paint_box_background(node, style, rect, frame, opacity, current, sink, stats, layer_cache);
    }
    // A collapsed table and its cells give their borders to the table's resolved lines, which
    // `paint_collapsed_table_borders` paints after the cells.
    if (collapses_borders(style)) {
        // nothing here
    } else if (has_dashed_or_dotted_border(style)) {
        // Dashed/dotted sides need segments; the ring and strip paths below cannot carry them.
        trimmed = paint_dashed_borders(style, rect, frame, opacity, current, device_scale, cull,
                                       sink, stats);
    } else if (const std::optional<RingBorder> ring =
                   rounded_ring(style, rect, opacity, current, device_scale)) {
        sink.fill_rounded_ring(rect, ring->color, ring->radius, ring->width);
        ++stats.borders;
    } else {
        paint_borders(style, rect, opacity, current, device_scale, sink, stats);
    }
    // The inset shadows sit above the background and border, below the content.
    paint_box_shadows(style, rect, uniform_radius(style, rect).value_or(0.0f), opacity, current,
                      sink, stats, ShadowLayer::Inset, reduce_effects);
    return trimmed;
}

} // namespace tessera::ui::paint::detail

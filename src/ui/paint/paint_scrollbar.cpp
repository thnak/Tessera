// SPDX-License-Identifier: MIT

#include "paint_scrollbar.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scrollbar.hpp"

#include <algorithm>

namespace tessera::ui::paint::detail {
namespace {

// A neutral grey reads on a light and on a dark surface; `scrollbar-color` (and the library's theme
// tokens through it) replaces it.
constexpr rhi::Color kThumbColor{0.5f, 0.5f, 0.5f, 0.55f};
// While the pointer holds the thumb (hovering the track or dragging) it is denser, so the grab
// point reads; a chosen colour keeps its hue and gains the same share of opacity.
constexpr float kHeldBoost = 1.45f;

rhi::Color thumb_color(const ScrollbarLook& look, bool held) {
    rhi::Color color = kThumbColor;
    if (look.has_thumb) {
        color = {look.thumb[0], look.thumb[1], look.thumb[2], look.thumb[3]};
    }
    if (held) {
        color.a = std::min(1.0f, color.a * kHeldBoost);
    }
    return color;
}

} // namespace

void paint_scrollbars(const Node& node, const rhi::Rect& rect, float opacity, PaintSink& sink,
                      PaintStats& stats) {
    const float alpha = node.scrollbar_alpha() * opacity;
    if (!(alpha > 0.0f)) {
        return;
    }
    const ScrollbarLook look = node.scrollbar_look();
    for (const ScrollbarAxis axis : {ScrollbarAxis::Vertical, ScrollbarAxis::Horizontal}) {
        const auto geometry = scrollbar_geometry(node, axis);
        if (!geometry.has_value()) {
            continue;
        }
        const float radius = scrollbar_thumb_width(node) * 0.5f;
        if (look.has_track) {
            // The visible track is the thumb's lane: as thick as the thumb, the length of the port.
            const bool vertical = axis == ScrollbarAxis::Vertical;
            const rhi::Rect lane =
                vertical ? rhi::Rect{rect.x + geometry->thumb.x, rect.y + node.scrollport_top(),
                                     geometry->thumb.width, geometry->track_hit.height}
                         : rhi::Rect{rect.x + node.scrollport_left(), rect.y + geometry->thumb.y,
                                     geometry->track_hit.width, geometry->thumb.height};
            rhi::Color track{look.track[0], look.track[1], look.track[2], look.track[3]};
            track.a *= alpha;
            sink.fill_rounded_rect(lane, track, radius);
        }
        rhi::Color color = thumb_color(look, node.scrollbar_held());
        color.a *= alpha;
        const rhi::Rect thumb{rect.x + geometry->thumb.x, rect.y + geometry->thumb.y,
                              geometry->thumb.width, geometry->thumb.height};
        sink.fill_rounded_rect(thumb, color, radius);
        ++stats.scrollbars;
    }
}

} // namespace tessera::ui::paint::detail

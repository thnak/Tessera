// SPDX-License-Identifier: MIT

#include "paint_scrollbar.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scrollbar.hpp"

namespace tessera::ui::paint::detail {
namespace {

// A neutral grey reads on a light and on a dark surface; the theme tokens of #1152 replace it.
constexpr rhi::Color kThumbColor{0.5f, 0.5f, 0.5f, 0.55f};

} // namespace

void paint_scrollbars(const Node& node, const rhi::Rect& rect, float opacity, PaintSink& sink,
                      PaintStats& stats) {
    const float alpha = node.scrollbar_alpha() * opacity;
    if (!(alpha > 0.0f)) {
        return;
    }
    for (const ScrollbarAxis axis : {ScrollbarAxis::Vertical, ScrollbarAxis::Horizontal}) {
        const auto geometry = scrollbar_geometry(node, axis);
        if (!geometry.has_value()) {
            continue;
        }
        rhi::Color color = kThumbColor;
        color.a *= alpha;
        const rhi::Rect thumb{rect.x + geometry->thumb.x, rect.y + geometry->thumb.y,
                              geometry->thumb.width, geometry->thumb.height};
        sink.fill_rounded_rect(thumb, color, kScrollbarThumbWidth * 0.5f);
        ++stats.scrollbars;
    }
}

} // namespace tessera::ui::paint::detail

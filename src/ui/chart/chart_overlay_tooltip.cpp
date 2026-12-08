// SPDX-License-Identifier: MIT
//
// The tooltip box of the chart overlay: a title, then one line per series with its colour swatch,
// its name and its value right-aligned. Placed beside the anchor, flipped and clamped to stay
// inside the raster.

#include "chart_overlay_internal.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart::detail {

using rendering::rhi::Rect;

void tooltip_box(ChartOverlayDraw& out, const ChartTooltip& tip, const ChartTextContext& text,
                 const OverlayTheme& theme, float width, float height) {
    const ChartTextBackend& be = *text.backend;
    const float s = text.scale > 0.0f ? text.scale : 1.0f;
    const float px = kTooltipPx * s;
    const float pad = 8.0f * s;
    const float gap = 12.0f * s; // name to value
    const float swatch = 8.0f * s;
    const float swatch_gap = 6.0f * s;
    const float line = be.ascent(px) + be.descent(px);
    const float line_gap = 3.0f * s;

    float name_w = 0.0f;
    float value_w = 0.0f;
    for (const ChartTooltipEntry& e : tip.entries) {
        name_w = std::max(name_w, be.width(e.series_name, px));
        value_w = std::max(value_w, be.width(e.value_text, px));
    }
    const bool has_title = !tip.title.empty();
    const float title_w = has_title ? be.width(tip.title, px) : 0.0f;
    const float rows_w = tip.entries.empty() ? 0.0f : swatch + swatch_gap + name_w + gap + value_w;
    const auto rows = static_cast<float>(tip.entries.size() + (has_title ? 1 : 0));
    if (rows == 0.0f) {
        return;
    }
    const float box_w = std::max(title_w, rows_w) + 2.0f * pad;
    const float box_h = rows * line + (rows - 1.0f) * line_gap + 2.0f * pad;

    // Beside the anchor, on the side with room: right and below by default.
    const float offset = 12.0f * s;
    float x = tip.position.x + offset;
    float y = tip.position.y + offset;
    if (x + box_w > width - 2.0f * s) {
        x = tip.position.x - offset - box_w;
    }
    if (y + box_h > height - 2.0f * s) {
        y = tip.position.y - offset - box_h;
    }
    x = std::clamp(x, 2.0f * s, std::max(2.0f * s, width - box_w - 2.0f * s));
    y = std::clamp(y, 2.0f * s, std::max(2.0f * s, height - box_h - 2.0f * s));
    x = std::round(x);
    y = std::round(y);
    const Rect box{x, y, box_w, box_h};
    out.tooltip_box = box;

    const float r = 4.0f * s;
    out.shapes.push_back(filled(theme.shadow, {x, y + 2.0f * s, box_w, box_h}, r));
    out.shapes.push_back(filled(theme.border, box, r));
    out.shapes.push_back(filled(theme.surface, {x + 1.0f, y + 1.0f, box_w - 2.0f, box_h - 2.0f},
                                std::max(0.0f, r - 1.0f)));

    float top = y + pad;
    const auto baseline = [&](float line_top) { return std::round(line_top + be.ascent(px)); };
    if (has_title) {
        out.runs.push_back(chart_text_run(tip.title, px, x + pad, baseline(top),
                                          ChartTextAnchor::Start, theme.muted));
        top += line + line_gap;
    }
    for (const ChartTooltipEntry& e : tip.entries) {
        const float cy = top + line * 0.5f;
        out.shapes.push_back(
            filled(e.color, {x + pad, std::round(cy - swatch * 0.5f), swatch, swatch}, 2.0f * s));
        out.runs.push_back(chart_text_run(e.series_name, px, x + pad + swatch + swatch_gap,
                                          baseline(top), ChartTextAnchor::Start, theme.text));
        out.runs.push_back(chart_text_run(e.value_text, px, x + box_w - pad, baseline(top),
                                          ChartTextAnchor::End, theme.text));
        top += line + line_gap;
    }
}

} // namespace tessera::ui::chart::detail

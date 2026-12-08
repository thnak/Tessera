// SPDX-License-Identifier: MIT
//
// The axis crosshair tags of the interaction overlay: a small box on the x axis with the category
// (or x value) under the crosshair and one on the y axis with the value at the pointer
// (docs/design/chart-axes-composition.md section 5). The guide lines are chart_overlay.cpp's.

#include "chart_overlay_internal.hpp"
#include "options_chart_composed.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart::detail {

namespace {

using rendering::rhi::Rect;

std::string y_value_text(const ChartSpec& spec, const OptionsChartScene& scene, float y) {
    const double f = std::clamp(static_cast<double>(scene.plot.bottom() - y) /
                                    static_cast<double>(scene.plot.height),
                                0.0, 1.0);
    if (scene.composed && !scene.axes.empty()) {
        const std::size_t a = left_axis(spec).value_or(0);
        const ChartAxis& axis = scene.axes[std::min(a, scene.axes.size() - 1)];
        return format_chart_label(axis.value_at(f), chart_y_axis_options(spec, a).labels.format, 2);
    }
    const double v = scene.value_min + f * (scene.value_max - scene.value_min);
    return format_chart_label(v, spec.options.yaxis.labels.format, 2);
}

} // namespace

void axis_crosshair_tags(ChartOverlayDraw& out, const ChartSpec& spec,
                         const OptionsChartScene& scene, const ChartTooltip& tip,
                         const ChartTextContext& text, const OverlayTheme& theme, float width,
                         float height) {
    const ChartOptions& o = spec.options;
    if (text.backend == nullptr || !tip.visible) {
        return;
    }
    const ChartTextBackend& be = *text.backend;
    const float s = text.scale > 0.0f ? text.scale : 1.0f;
    const float px = 11.0f * s;
    const float pad = 4.0f * s;
    const float line = be.ascent(px) + be.descent(px);
    const float h = line + 2.0f * pad;
    const Rect& plot = scene.plot;
    const auto draw = [&](const std::string& label, Rect box) {
        box.x = std::round(
            std::clamp(box.x, 2.0f * s, std::max(2.0f * s, width - box.width - 2.0f * s)));
        box.y = std::round(
            std::clamp(box.y, 2.0f * s, std::max(2.0f * s, height - box.height - 2.0f * s)));
        out.shapes.push_back(filled(theme.border, box, 3.0f * s));
        out.shapes.push_back(
            filled(theme.surface, {box.x + 1.0f, box.y + 1.0f, box.width - 2.0f, box.height - 2.0f},
                   2.0f * s));
        out.runs.push_back(chart_text_run(label, px, box.x + pad,
                                          std::round(box.y + pad + be.ascent(px)),
                                          ChartTextAnchor::Start, theme.text));
    };
    if (o.xaxis.crosshair.enabled && o.xaxis.crosshair.show_label && tip.crosshair.vertical &&
        !tip.title.empty()) {
        const float w = be.width(tip.title, px) + 2.0f * pad;
        const bool above = scene.composed && o.xaxis.opposite;
        draw(tip.title, {tip.crosshair.x - w * 0.5f,
                         above ? plot.y - h - 2.0f * s : plot.bottom() + 2.0f * s, w, h});
    }
    if (o.yaxis.crosshair.enabled && o.yaxis.crosshair.show_label && tip.crosshair.horizontal &&
        !scene.horizontal) {
        const std::string label = y_value_text(spec, scene, tip.crosshair.y);
        const float w = be.width(label, px) + 2.0f * pad;
        const bool right = scene.composed && !left_axis(spec).has_value();
        draw(label, {right ? plot.right() + 2.0f * s : plot.x - w - 2.0f * s,
                     tip.crosshair.y - h * 0.5f, w, h});
    }
}

} // namespace tessera::ui::chart::detail

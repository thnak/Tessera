// SPDX-License-Identifier: MIT
//
// The no-data and loading frames of the options chart (chart_empty_state.hpp): axis rules, the
// skeleton of the chart's kind while loading, and the centred message.

#include "chart_overlay_internal.hpp"
#include "options_chart_internal.hpp"
#include "tessera/ui/chart/chart_curve.hpp"
#include "tessera/ui/chart/chart_shape.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace tessera::ui::chart {

bool chart_has_data(const ChartSpec& spec) noexcept {
    for (const ChartSeriesSpec& s : spec.series) {
        if (std::ranges::any_of(s.data, [](double v) { return std::isfinite(v); })) {
            return true;
        }
        if (std::ranges::any_of(s.points, [](const ChartScatterPoint& p) {
                return std::isfinite(p.x) && std::isfinite(p.y);
            })) {
            return true;
        }
    }
    return false;
}

ChartEmptyState chart_empty_state(const ChartSpec& spec) noexcept {
    if (spec.options.loading.enabled) {
        return ChartEmptyState::Loading;
    }
    if (spec.options.no_data.enabled && !chart_has_data(spec)) {
        return ChartEmptyState::NoData;
    }
    return ChartEmptyState::None;
}

namespace detail {
namespace {

using path::PointF;
using rendering::rhi::Rect;

// Fixed shapes, so the skeleton is the same on every host and every frame but its pulse.
constexpr std::array<float, 7> kBarHeights{0.45f, 0.70f, 0.35f, 0.85f, 0.55f, 0.65f, 0.40f};
constexpr std::array<float, 8> kLineLevels{0.35f, 0.55f, 0.45f, 0.70f, 0.60f, 0.80f, 0.65f, 0.75f};
constexpr std::array<PointF, 12> kDots{{{0.10f, 0.30f},
                                        {0.18f, 0.55f},
                                        {0.27f, 0.42f},
                                        {0.35f, 0.70f},
                                        {0.44f, 0.38f},
                                        {0.52f, 0.62f},
                                        {0.60f, 0.50f},
                                        {0.68f, 0.78f},
                                        {0.76f, 0.45f},
                                        {0.83f, 0.66f},
                                        {0.90f, 0.35f},
                                        {0.95f, 0.58f}}};

void skeleton(EmptyStateDraw& out, const ChartSpec& spec, const Rect& plot, path::Rgba8 color) {
    path::PathShape fill = solid(color);
    switch (spec.type) {
    case ChartType::Bar: {
        const float band = plot.width / static_cast<float>(kBarHeights.size());
        for (std::size_t i = 0; i < kBarHeights.size(); ++i) {
            const float h = plot.height * kBarHeights[i];
            append_rounded_rect(
                fill.path,
                {plot.x + band * (static_cast<float>(i) + 0.2f), plot.bottom() - h, band * 0.6f, h},
                {3.0f, 3.0f, 0.0f, 0.0f});
        }
        break;
    }
    case ChartType::Scatter:
    case ChartType::Bubble:
        for (const PointF& d : kDots) {
            append_marker(fill.path, ChartMarkerShape::Circle,
                          {plot.x + d.x * plot.width, plot.bottom() - d.y * plot.height}, 5.0f);
        }
        break;
    default: { // line and area
        std::vector<PointF> points;
        const float step = plot.width / static_cast<float>(kLineLevels.size() - 1);
        for (std::size_t i = 0; i < kLineLevels.size(); ++i) {
            points.push_back({plot.x + step * static_cast<float>(i),
                              plot.bottom() - plot.height * kLineLevels[i]});
        }
        if (spec.type == ChartType::Area) {
            path::PathShape area = solid(with_opacity(color, 0.35f));
            area.path.segments = build_area_path(points, ChartCurve::Smooth, plot.bottom());
            out.shapes.push_back(std::move(area));
        }
        path::PathShape line;
        path::StrokeStyle st;
        st.color = color;
        st.width = 3.0f;
        st.cap = path::LineCap::round;
        st.join = path::LineJoin::round;
        line.paint.stroke = st;
        line.path.segments = build_curve_path(points, ChartCurve::Smooth);
        out.shapes.push_back(std::move(line));
        return;
    }
    }
    out.shapes.push_back(std::move(fill));
}

} // namespace

EmptyStateDraw build_empty_state(const ChartSpec& spec, std::uint32_t width, std::uint32_t height,
                                 const ChartTextContext* text, bool loading, float pulse) {
    EmptyStateDraw out;
    const float inset = kOptionsChartInset;
    const auto w = static_cast<float>(width);
    const auto h = static_cast<float>(height);
    if (w <= 2.0f * inset + 2.0f || h <= 2.0f * inset + 2.0f) {
        return out;
    }
    const Rect plot{inset, inset, w - 2.0f * inset, h - 2.0f * inset};
    const OptionsChartPalette pal = options_chart_palette(spec.options);
    const ChartTextPalette tp = text_palette(spec.options, pal);
    path::PathShape axes = solid(pal.axis);
    append_rounded_rect(axes.path, {plot.x, plot.y, 1.0f, plot.height}, {});
    append_rounded_rect(axes.path, {plot.x, plot.bottom() - 1.0f, plot.width, 1.0f}, {});
    out.shapes.push_back(std::move(axes));
    if (loading) {
        const float alpha = std::clamp(pulse, 0.0f, 1.0f) * 0.55f;
        skeleton(out, spec, plot, with_opacity(tp.muted, alpha));
    }
    if (text != nullptr && text->backend != nullptr) {
        const std::string& words = loading ? spec.options.loading.text : spec.options.no_data.text;
        const float size =
            loading ? spec.options.loading.font_size : spec.options.no_data.font_size;
        const float scale = text->scale > 0.0f ? text->scale : 1.0f;
        if (!words.empty()) {
            const float px = size * scale;
            const float asc = text->backend->ascent(px);
            const float baseline = h * 0.5f + (asc - text->backend->descent(px)) * 0.5f;
            if (loading) { // a plate keeps the words legible over the skeleton
                const float tw = text->backend->width(words, px);
                const float pad = 6.0f * scale;
                path::PathShape plate = solid(overlay_theme(spec.options).surface);
                append_rounded_rect(plate.path,
                                    {w * 0.5f - tw * 0.5f - pad, baseline - asc - pad * 0.5f,
                                     tw + 2.0f * pad, asc + text->backend->descent(px) + pad},
                                    {4.0f * scale, 4.0f * scale, 4.0f * scale, 4.0f * scale});
                out.shapes.push_back(std::move(plate));
            }
            out.runs.push_back(
                chart_text_run(words, px, w * 0.5f, baseline, ChartTextAnchor::Middle, tp.text));
        }
    }
    return out;
}

} // namespace detail
} // namespace tessera::ui::chart

// SPDX-License-Identifier: MIT
//
// Text of the polar charts: layout of the title and legend, legend swatches, data labels, radar
// axis labels and the gauge readout. See polar_chart.hpp and docs/design/chart-polar.md.

#include "chart_polar_internal.hpp"
#include "options_chart_internal.hpp"
#include "polar_chart_internal.hpp"
#include "tessera/ui/chart/chart_polar_draw.hpp"
#include "tessera/ui/chart/chart_text.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace tessera::ui::chart::detail {

using rendering::path::PointF;
using rendering::path::Rgba8;

namespace {

// Dark ink on a light fill and white on a dark one.
Rgba8 ink_on(Rgba8 bg) noexcept {
    const float lum = (0.2126f * bg.r + 0.7152f * bg.g + 0.0722f * bg.b) / 255.0f;
    return lum > 0.6f ? Rgba8{17, 24, 39, 255} : Rgba8{255, 255, 255, 255};
}

std::string label_text(const ChartSpec& spec, double v) {
    return format_chart_label(v, spec.options.data_labels.format, 2);
}

float scale_of(const ChartTextContext& c) noexcept {
    return c.scale > 0.0f ? c.scale : 1.0f;
}

} // namespace

ChartTextLayout polar_text_layout(const ChartSpec& spec, const OptionsChartPalette& pal,
                                  const ChartTextContext& context, std::uint32_t width,
                                  std::uint32_t height, std::span<const bool> hidden) {
    if (context.backend == nullptr) {
        return {};
    }
    // The generic layout lays out axes too: a polar chart has none, and its legend lists the
    // items (points, or series for a radar) rather than the series.
    ChartSpec s = spec;
    s.options.xaxis.show = false;
    s.options.yaxis.show = false;
    s.options.legend.show = spec.options.legend.show && spec.type != ChartType::Gauge;
    s.options.legend.entries.clear();
    if (spec.options.polar.rtl) { // right-to-left: the legend and the title swap edges
        auto& lp = s.options.legend.position;
        lp = lp == ChartLegendPosition::Left    ? ChartLegendPosition::Right
             : lp == ChartLegendPosition::Right ? ChartLegendPosition::Left
                                                : lp;
        for (ChartTitleOptions* t : {&s.options.title, &s.options.subtitle}) {
            t->align = t->align == ChartTextAlign::Left    ? ChartTextAlign::Right
                       : t->align == ChartTextAlign::Right ? ChartTextAlign::Left
                                                           : t->align;
        }
    }
    const std::size_t n = polar_item_count(spec);
    for (std::size_t i = 0; i < n; ++i) {
        ChartLegendEntry e;
        e.name =
            spec.type == ChartType::Radar ? polar_series_name(spec, i) : polar_item_name(spec, i);
        e.color = pal.series[i % pal.series.size()];
        e.hidden = polar_is_hidden(hidden, i);
        s.options.legend.entries.push_back(std::move(e));
    }
    return layout_chart_text(s, ChartTextAxes{}, context, text_palette(spec.options, pal), width,
                             height);
}

PolarPads polar_pads(const ChartSpec& spec, const ChartTextContext& context) {
    PolarPads pads;
    const float s = scale_of(context);
    if (context.backend == nullptr) {
        pads.x = pads.y = 6.0f * s;
        return pads;
    }
    const ChartTextBackend& be = *context.backend;
    if (spec.type == ChartType::Radar) {
        const ChartAxisLabelOptions& l = spec.options.xaxis.labels;
        const float px = l.font_size * s;
        pads.y = pads.x = 6.0f * s;
        if (spec.options.xaxis.show && l.show) {
            float widest = 0.0f;
            std::size_t spokes = spec.options.xaxis.categories.size();
            for (const ChartSeriesSpec& series : spec.series) {
                spokes = std::max(spokes, series.data.size());
            }
            for (std::size_t k = 0; k < std::min(spokes, kMaxPolarItems); ++k) {
                widest = std::max(widest, be.width(polar_item_name(spec, k), px));
            }
            pads.x += widest;
            pads.y += be.ascent(px) + be.descent(px);
        }
    } else if (spec.type == ChartType::Gauge && spec.options.data_labels.enabled &&
               spec.options.polar.show_range_labels) {
        const float px = spec.options.data_labels.font_size * s;
        pads.y = be.ascent(px) + be.descent(px) + 4.0f * s;
    }
    return pads;
}

std::vector<rendering::path::PathShape> polar_legend_shapes(const ChartTextLayout& layout,
                                                            const Rgba8& muted, float scale) {
    std::vector<rendering::path::PathShape> shapes;
    for (const ChartLegendSwatch& sw : layout.swatches) {
        rendering::path::PathShape shape;
        append_rounded_rect(shape.path, sw.rect,
                            {2.0f * scale, 2.0f * scale, 2.0f * scale, 2.0f * scale});
        shape.paint.fill = sw.color;
        shapes.push_back(std::move(shape));
    }
    for (const rendering::rhi::Rect& r : layout.strikes) {
        rendering::path::PathShape shape;
        append_rounded_rect(shape.path, r, {});
        shape.paint.fill = muted;
        shapes.push_back(std::move(shape));
    }
    return shapes;
}

namespace {

struct Labels {
    const ChartSpec& spec;
    const OptionsChartPalette& pal;
    const ChartTextBackend& be;
    const PolarLayout& layout;
    float s;
    ChartTextPalette tp;
    std::vector<ChartTextRun>& out;

    float baseline_for_center(float y, float px) const {
        return y + 0.5f * (be.ascent(px) - be.descent(px));
    }

    void data_labels() {
        const ChartDataLabelsOptions& dl = spec.options.data_labels;
        const float px = dl.font_size * s;
        const float line = be.ascent(px) + be.descent(px);
        for (const PolarMark& m : layout.marks) {
            if (m.hidden) {
                continue;
            }
            const std::string text = label_text(spec, m.value);
            const float w = be.width(text, px);
            const Rgba8 fill = polar_mark_color(spec, pal, m);
            switch (m.kind) {
            case PolarMarkKind::Ring: {
                const float thick = m.r_out - m.r_in;
                const float rm = 0.5f * (m.r_in + m.r_out);
                if (m.fraction > 0.0f && thick >= line &&
                    std::fabs(m.a1 - m.a0) * rm >= w + 4.0f * s) {
                    out.push_back(chart_text_run(text, px, m.anchor.x,
                                                 baseline_for_center(m.anchor.y, px),
                                                 ChartTextAnchor::Middle, ink_on(fill)));
                }
                break;
            }
            case PolarMarkKind::Wedge:
                if (m.r_out >= line * 1.6f && m.fraction > 0.0f) {
                    out.push_back(chart_text_run(text, px, m.anchor.x,
                                                 baseline_for_center(m.anchor.y, px),
                                                 ChartTextAnchor::Middle, ink_on(fill)));
                }
                break;
            case PolarMarkKind::Segment: {
                const float avail = 0.5f * (m.rect.width + 2.0f * m.bottom_half) * 0.92f;
                std::string full = std::format("{}: {}", polar_item_name(spec, m.index), text);
                std::string chosen = be.width(full, px) <= avail ? std::move(full) : text;
                if (m.rect.height >= line && be.width(chosen, px) <= avail) {
                    out.push_back(chart_text_run(std::move(chosen), px, m.anchor.x,
                                                 baseline_for_center(m.anchor.y, px),
                                                 ChartTextAnchor::Middle, ink_on(fill)));
                }
                break;
            }
            case PolarMarkKind::Vertex: {
                const float push = (std::max(spec.options.markers.size, 3.0f) + 4.0f) * s;
                const PointF at = polar_point(layout.center, m.r_out + push, m.a0);
                out.push_back(chart_text_run(
                    text, px, at.x, baseline_for_center(at.y, px) + std::sin(m.a0) * 0.5f * line,
                    ChartTextAnchor::Middle, tp.text));
                break;
            }
            case PolarMarkKind::Arc:
                break;
            }
        }
    }

    void gauge() {
        if (layout.marks.empty()) {
            return;
        }
        const PolarMark& m = layout.marks.front();
        const ChartDataLabelsOptions& dl = spec.options.data_labels;
        const float px = std::clamp(layout.outer_radius * 0.34f, dl.font_size * s, 40.0f * s);
        const float name_px = dl.font_size * s;
        const std::string text = label_text(spec, m.value);
        const float block = be.ascent(px) + be.descent(px);
        const bool has_name = !spec.series.empty() && !spec.series.front().name.empty();
        const float total = block + (has_name ? be.ascent(name_px) + be.descent(name_px) : 0.0f);
        const float top = layout.center.y - 0.5f * total +
                          (std::fabs(layout.end_angle - layout.start_angle) <= kPolarPi + 1e-3f
                               ? -0.3f * layout.outer_radius
                               : 0.0f);
        out.push_back(chart_text_run(text, px, layout.center.x, top + be.ascent(px),
                                     ChartTextAnchor::Middle, tp.text));
        if (has_name) {
            out.push_back(chart_text_run(spec.series.front().name, name_px, layout.center.x,
                                         top + block + be.ascent(name_px), ChartTextAnchor::Middle,
                                         tp.muted));
        }
        if (spec.options.polar.show_range_labels) {
            const float rm = 0.5f * (layout.inner_radius + layout.outer_radius);
            const std::pair<double, float> ends[2]{{layout.domain_min, layout.start_angle},
                                                   {layout.domain_max, layout.end_angle}};
            for (const auto& [v, a] : ends) {
                const PointF at = polar_point(layout.center, rm, a);
                const float y = polar_point(layout.center, layout.outer_radius, a).y;
                const float y2 = polar_point(layout.center, layout.inner_radius, a).y;
                out.push_back(chart_text_run(label_text(spec, v), name_px, at.x,
                                             std::max(y, y2) + 3.0f * s + be.ascent(name_px),
                                             ChartTextAnchor::Middle, tp.muted));
            }
        }
    }

    void radar_axes() {
        const ChartOptions& o = spec.options;
        if (o.xaxis.show && o.xaxis.labels.show) {
            const float px = o.xaxis.labels.font_size * s;
            const float line = be.ascent(px) + be.descent(px);
            for (std::size_t k = 0; k < layout.spoke_angles.size(); ++k) {
                const float a = layout.spoke_angles[k];
                const PointF at = polar_point(layout.center, layout.outer_radius + 6.0f * s, a);
                const float c = std::cos(a);
                const ChartTextAnchor anchor = c > 0.3f    ? ChartTextAnchor::Start
                                               : c < -0.3f ? ChartTextAnchor::End
                                                           : ChartTextAnchor::Middle;
                out.push_back(chart_text_run(
                    polar_item_name(spec, k), px, at.x,
                    baseline_for_center(at.y, px) + std::sin(a) * 0.5f * line, anchor, tp.muted));
            }
        }
        if (o.yaxis.show && o.yaxis.labels.show && !layout.spoke_angles.empty()) {
            const float px = o.yaxis.labels.font_size * s;
            const int decimals = chart_tick_decimals(layout.grid_values);
            for (std::size_t i = 0; i < layout.grid_values.size(); ++i) {
                const PointF at =
                    polar_point(layout.center, layout.grid_radii[i], layout.spoke_angles[0]);
                out.push_back(chart_text_run(
                    format_chart_label(layout.grid_values[i], o.yaxis.labels.format, decimals), px,
                    at.x - 4.0f * s, baseline_for_center(at.y, px), ChartTextAnchor::End,
                    tp.muted));
            }
        }
    }
};

} // namespace

std::vector<ChartTextRun> polar_label_runs(const ChartSpec& spec, const OptionsChartPalette& pal,
                                           const ChartTextContext& context,
                                           const PolarLayout& layout) {
    std::vector<ChartTextRun> out;
    if (context.backend == nullptr || layout.marks.empty()) {
        return out;
    }
    Labels l{
        spec, pal, *context.backend, layout, scale_of(context), text_palette(spec.options, pal),
        out};
    if (spec.type == ChartType::Radar) {
        l.radar_axes();
    }
    if (spec.type == ChartType::Gauge) {
        if (spec.options.data_labels.enabled) {
            l.gauge();
        }
    } else if (spec.options.data_labels.enabled) {
        l.data_labels();
    }
    return out;
}

} // namespace tessera::ui::chart::detail

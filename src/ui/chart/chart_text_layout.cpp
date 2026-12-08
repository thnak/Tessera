// SPDX-License-Identifier: MIT
//
// Chart text layout: margins, title block, axis titles, legend and the placement of the axis label
// runs. See chart_text_layout.hpp and docs/design/chart-text.md.

#include "chart_text_internal.hpp"
#include "tessera/ui/chart/chart_text_layout.hpp"

#include <algorithm>
#include <cmath>
#include <format>

namespace tessera::ui::chart {
namespace {

using detail::AxisPlan;
using detail::TextMetrics;
using rendering::rhi::Rect;

constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
constexpr float kTickGap = 6.0f;   // plot edge to its tick labels
constexpr float kLabelGap = 4.0f;  // plot edge to the bottom labels, label to title
constexpr float kBlockGap = 6.0f;  // title block to the plot
constexpr float kSwatchGap = 6.0f; // swatch to its name
constexpr float kEntryGap = 14.0f; // between legend entries in a row
constexpr float kRowGap = 4.0f;    // between legend rows
constexpr float kLegendGap = 8.0f; // legend block to the rest
constexpr float kMinPlot = 16.0f;  // smallest plot side that keeps the text, in scaled pixels

struct LegendEntry {
    std::string name;
    float width = 0.0f; // swatch, gap and name
    rendering::path::Rgba8 color;
    bool hidden = false;
    bool has_color = false; // false: the palette colour of the entry's index
};

struct LegendPlan {
    std::vector<LegendEntry> entries;
    std::vector<std::vector<std::size_t>> rows;
    float width = 0.0f;
    float height = 0.0f;
    float row_height = 0.0f;
    float row_gap = 0.0f;
    float px = 0.0f;
    float marker = 0.0f;
    TextMetrics metrics;
    float swatch_gap = 0.0f;
    float entry_gap = 0.0f;
};

LegendPlan plan_legend(const ChartSpec& spec, const ChartTextBackend& be, float s, bool horizontal,
                       float available) {
    LegendPlan p;
    const ChartLegendOptions& lo = spec.options.legend;
    p.px = lo.font_size * s;
    p.marker = lo.marker_size * s;
    p.metrics = detail::text_metrics(be, p.px);
    p.row_height = std::max(p.metrics.line, p.marker);
    p.swatch_gap = kSwatchGap * s;
    p.entry_gap = kEntryGap * s;
    p.row_gap = (horizontal ? kRowGap : kSwatchGap) * s;
    const std::vector<ChartLegendEntry>& given = lo.entries;
    const std::size_t count = given.empty() ? spec.series.size() : given.size();
    for (std::size_t i = 0; i < count; ++i) {
        LegendEntry e;
        if (given.empty()) {
            e.name =
                spec.series[i].name.empty() ? std::format("Series {}", i + 1) : spec.series[i].name;
        } else {
            e.name = given[i].name;
            e.color = given[i].color;
            e.hidden = given[i].hidden;
            e.has_color = true;
        }
        e.width = p.marker + p.swatch_gap + be.width(e.name, p.px);
        p.entries.push_back(std::move(e));
    }
    float row_width = 0.0f;
    for (std::size_t i = 0; i < p.entries.size(); ++i) {
        const float add = p.entries[i].width + (row_width > 0.0f ? p.entry_gap : 0.0f);
        if (!horizontal || p.rows.empty() || (row_width + add > available && row_width > 0.0f)) {
            p.rows.emplace_back();
            row_width = 0.0f;
        }
        row_width += p.entries[i].width + (row_width > 0.0f ? p.entry_gap : 0.0f);
        p.rows.back().push_back(i);
        p.width = std::max(p.width, row_width);
    }
    const auto rows = static_cast<float>(p.rows.size());
    p.height = rows > 0.0f ? rows * p.row_height + (rows - 1.0f) * p.row_gap : 0.0f;
    return p;
}

float row_width(const LegendPlan& p, const std::vector<std::size_t>& row) {
    float w = 0.0f;
    for (const std::size_t i : row) {
        w += p.entries[i].width + (w > 0.0f ? p.entry_gap : 0.0f);
    }
    return w;
}

void emit_legend(ChartTextLayout& out, const LegendPlan& p, const ChartTextPalette& pal, float x0,
                 float y0, float block_width, bool centered) {
    float y = y0;
    for (const std::vector<std::size_t>& row : p.rows) {
        float x = centered ? x0 + (block_width - row_width(p, row)) * 0.5f : x0;
        for (const std::size_t i : row) {
            const LegendEntry& e = p.entries[i];
            rendering::path::Rgba8 color =
                e.has_color ? e.color : pal.series[i % pal.series.size()];
            if (e.hidden) {
                color.a = static_cast<std::uint8_t>(color.a / 3); // a ghost swatch: off, not gone
            }
            out.swatches.push_back(
                {{x, y + (p.row_height - p.marker) * 0.5f, p.marker, p.marker}, color});
            const float text_x = x + p.marker + p.swatch_gap;
            const float baseline = y + (p.row_height - p.metrics.line) * 0.5f + p.metrics.ascent;
            out.runs.push_back(chart_text_run(e.name, p.px, text_x, baseline,
                                              ChartTextAnchor::Start,
                                              e.hidden ? pal.muted : pal.text));
            if (e.hidden) {
                const float thickness = std::max(1.0f, std::round(p.px / 12.0f));
                out.strikes.push_back({text_x, baseline - p.metrics.ascent * 0.35f,
                                       e.width - p.marker - p.swatch_gap, thickness});
            }
            out.legend_hits.push_back({{x, y, e.width, p.row_height}, i});
            x += p.entries[i].width + p.entry_gap;
        }
        y += p.row_height + p.row_gap;
    }
}

float aligned_x(ChartTextAlign align, float width, float inset, ChartTextAnchor& anchor) {
    switch (align) {
    case ChartTextAlign::Center:
        anchor = ChartTextAnchor::Middle;
        return width * 0.5f;
    case ChartTextAlign::Right:
        anchor = ChartTextAnchor::End;
        return width - inset;
    case ChartTextAlign::Left:
        break;
    }
    anchor = ChartTextAnchor::Start;
    return inset;
}

} // namespace

ChartTextRun chart_text_run(std::string text, float px, float x, float baseline,
                            ChartTextAnchor anchor, rendering::path::Rgba8 color, float rotation) {
    ChartTextRun run;
    run.text = std::move(text);
    run.px = px;
    run.x = x;
    run.y = baseline;
    run.anchor = anchor;
    run.color = color;
    run.rotation = rotation;
    return run;
}

void chart_text_clamp_x(const ChartTextBackend& backend, ChartTextRun& run, float width,
                        float margin) {
    if (run.rotation != 0.0f) {
        return;
    }
    const float w = backend.width(run.text, run.px);
    const float left = run.x - (run.anchor == ChartTextAnchor::Middle ? w * 0.5f
                                : run.anchor == ChartTextAnchor::End  ? w
                                                                      : 0.0f);
    float shift = 0.0f;
    if (left + w > width - margin) {
        shift = width - margin - (left + w);
    }
    if (left + shift < margin) {
        shift = margin - left;
    }
    run.x += shift;
}

ChartTextLayout layout_chart_text(const ChartSpec& spec, const ChartTextAxes& axes,
                                  const ChartTextContext& context, const ChartTextPalette& pal,
                                  std::uint32_t width, std::uint32_t height) {
    ChartTextLayout out;
    if (context.backend == nullptr || width == 0 || height == 0 || pal.series.empty()) {
        return out;
    }
    const ChartTextBackend& be = *context.backend;
    const ChartOptions& o = spec.options;
    const float s = context.scale > 0.0f ? context.scale : 1.0f;
    const float W = static_cast<float>(width);
    const float H = static_cast<float>(height);
    const float inset = kChartTextInset * s;

    // Title block.
    const bool has_title = !o.title.text.empty();
    const bool has_subtitle = !o.subtitle.text.empty();
    const TextMetrics title_m = detail::text_metrics(be, o.title.font_size * s);
    const TextMetrics sub_m = detail::text_metrics(be, o.subtitle.font_size * s);
    float block = 0.0f;
    if (has_title) {
        block += title_m.line;
    }
    if (has_subtitle) {
        block += (has_title ? kLabelGap * s : 0.0f) + sub_m.line;
    }
    if (block > 0.0f) {
        block += kBlockGap * s;
    }

    // Legend.
    const bool legend = o.legend.show && !spec.series.empty();
    const ChartLegendPosition lp = o.legend.position;
    const bool legend_horizontal =
        lp == ChartLegendPosition::Top || lp == ChartLegendPosition::Bottom;
    LegendPlan lg;
    if (legend) {
        lg = plan_legend(spec, be, s, legend_horizontal, W - 2.0f * inset);
    }
    const float legend_left =
        legend && lp == ChartLegendPosition::Left ? lg.width + kLegendGap * s : 0.0f;
    const float legend_right =
        legend && lp == ChartLegendPosition::Right ? lg.width + kLegendGap * s : 0.0f;
    const float legend_top =
        legend && lp == ChartLegendPosition::Top ? lg.height + kLegendGap * s : 0.0f;
    const float legend_bottom =
        legend && lp == ChartLegendPosition::Bottom ? lg.height + kLegendGap * s : 0.0f;

    // Axis titles.
    const bool y_title = o.yaxis.show && !o.yaxis.title.text.empty();
    const bool x_title = o.xaxis.show && !o.xaxis.title.text.empty();
    const TextMetrics yt_m = detail::text_metrics(be, o.yaxis.title.font_size * s);
    const TextMetrics xt_m = detail::text_metrics(be, o.xaxis.title.font_size * s);

    // Horizontal margins first: the bottom labels are trimmed to the plot width they will get.
    const AxisPlan yplan =
        detail::prepare_axis(be, axes.y, o.yaxis.labels, o.yaxis.show, s, 0.4f * W, false);
    const float y_labels_w = detail::left_labels_width(yplan, kTickGap * s);
    const float left =
        inset + legend_left + (y_title ? yt_m.line + kLabelGap * s : 0.0f) + y_labels_w;
    const float right = inset + legend_right + axes.right_reserve;
    const AxisPlan xplan = detail::prepare_axis(be, axes.x, o.xaxis.labels, o.xaxis.show, s,
                                                std::max(0.0f, W - left - right), true);
    const float x_labels_h = detail::bottom_labels_height(xplan, kLabelGap * s);
    const float top = inset + block + legend_top + axes.top_reserve;
    const float bottom = inset + legend_bottom + x_labels_h + axes.bottom_reserve +
                         (x_title ? kLabelGap * s + xt_m.line : 0.0f);

    out.plot = {left, top, W - left - right, H - top - bottom};
    if (out.plot.width < kMinPlot * s || out.plot.height < kMinPlot * s) {
        out.plot = {};
        return out;
    }
    const Rect& plot = out.plot;
    const rendering::path::Rgba8 text = pal.text;
    const rendering::path::Rgba8 muted = pal.muted;

    if (has_title) {
        ChartTextAnchor anchor{};
        const float x = aligned_x(o.title.align, W, inset, anchor);
        out.runs.push_back(chart_text_run(o.title.text, o.title.font_size * s, x,
                                          inset + title_m.ascent, anchor, text));
    }
    if (has_subtitle) {
        ChartTextAnchor anchor{};
        const float x = aligned_x(o.subtitle.align, W, inset, anchor);
        const float y = inset + (has_title ? title_m.line + kLabelGap * s : 0.0f);
        out.runs.push_back(chart_text_run(o.subtitle.text, o.subtitle.font_size * s, x,
                                          y + sub_m.ascent, anchor, muted));
    }

    // Left axis labels, right-aligned at the plot and centred on their tick.
    for (const std::size_t i : detail::visible_labels(yplan, false, o.yaxis.labels.hide_overlapping,
                                                      plot.y, plot.height, 2.0f * s)) {
        const detail::PreparedLabel& l = yplan.labels[i];
        const float y = plot.y + l.position * plot.height;
        out.runs.push_back(chart_text_run(l.text, yplan.px, plot.x - kTickGap * s,
                                          y + (yplan.metrics.ascent - yplan.metrics.descent) * 0.5f,
                                          ChartTextAnchor::End, muted));
        ++out.y_labels_shown;
    }

    // Bottom axis labels: horizontal and centred, or rotated about the end nearest the tick.
    const float r = xplan.rotation * kDegToRad;
    out.x_rotation = xplan.rotation;
    for (const std::size_t i : detail::visible_labels(xplan, true, o.xaxis.labels.hide_overlapping,
                                                      plot.x, plot.width, 4.0f * s)) {
        const detail::PreparedLabel& l = xplan.labels[i];
        const float x = plot.x + l.position * plot.width;
        const float top_gap = plot.bottom() + axes.bottom_reserve + kLabelGap * s;
        ChartTextRun run;
        if (xplan.rotation == 0.0f) {
            run = chart_text_run(l.text, xplan.px, x, top_gap + xplan.metrics.ascent,
                                 ChartTextAnchor::Middle, muted);
            chart_text_clamp_x(be, run, W, 2.0f * s);
        } else {
            const float shift =
                std::fabs(std::sin(r)) * (xplan.metrics.ascent - xplan.metrics.descent) * 0.5f;
            run = chart_text_run(l.text, xplan.px, x + (xplan.rotation < 0.0f ? shift : -shift),
                                 top_gap + std::fabs(std::cos(r)) * xplan.metrics.ascent,
                                 xplan.rotation < 0.0f ? ChartTextAnchor::End
                                                       : ChartTextAnchor::Start,
                                 muted, xplan.rotation);
        }
        out.runs.push_back(std::move(run));
        ++out.x_labels_shown;
    }

    // Axis titles.
    if (x_title) {
        const float y =
            plot.bottom() + axes.bottom_reserve + x_labels_h + kLabelGap * s + xt_m.ascent;
        out.runs.push_back(chart_text_run(o.xaxis.title.text, o.xaxis.title.font_size * s,
                                          plot.x + plot.width * 0.5f, y, ChartTextAnchor::Middle,
                                          muted));
        chart_text_clamp_x(be, out.runs.back(), W, 2.0f * s);
    }
    if (y_title) {
        const float x = inset + legend_left + yt_m.ascent;
        out.runs.push_back(chart_text_run(o.yaxis.title.text, o.yaxis.title.font_size * s, x,
                                          plot.y + plot.height * 0.5f, ChartTextAnchor::Middle,
                                          muted, -90.0f));
    }

    // Legend, centred along its edge.
    if (legend) {
        switch (lp) {
        case ChartLegendPosition::Top:
            emit_legend(out, lg, pal, inset, inset + block, W - 2.0f * inset, true);
            break;
        case ChartLegendPosition::Bottom:
            emit_legend(out, lg, pal, inset, H - inset - lg.height, W - 2.0f * inset, true);
            break;
        case ChartLegendPosition::Left:
            emit_legend(out, lg, pal, inset, plot.y + (plot.height - lg.height) * 0.5f, lg.width,
                        false);
            break;
        case ChartLegendPosition::Right:
            emit_legend(out, lg, pal, W - inset - lg.width,
                        plot.y + (plot.height - lg.height) * 0.5f, lg.width, false);
            break;
        }
    }
    return out;
}

} // namespace tessera::ui::chart

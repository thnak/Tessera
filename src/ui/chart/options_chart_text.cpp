// SPDX-License-Identifier: MIT
//
// The text of an options chart: the axis labels a scene implies, the legend swatches and the data
// labels at the bar, point and mark anchors. The layout itself is chart_text_layout.hpp; this file
// is the glue that knows the scene (docs/design/chart-text.md).

#include "chart_text_internal.hpp"
#include "options_chart_composed.hpp"
#include "options_chart_internal.hpp"
#include "tessera/ui/chart/chart_shape.hpp"

#include <algorithm>
#include <cmath>
#include <string>

namespace tessera::ui::chart::detail {
namespace {

using rendering::rhi::Rect;

void numeric_axis(const std::vector<double>& ticks, double lo, double hi,
                  const ChartAxisLabelOptions& options, bool from_top, ChartAxisLabels& out) {
    const int decimals = chart_tick_decimals(ticks);
    for (const double t : ticks) {
        const float fraction = static_cast<float>((t - lo) / (hi - lo));
        out.labels.push_back(format_chart_label(t, options.format, decimals));
        out.positions.push_back(from_top ? 1.0f - fraction : fraction);
    }
}

void category_axis(const ChartSpec& spec, std::size_t count, ChartAxisLabels& out) {
    const std::vector<std::string>& names = spec.options.xaxis.categories;
    out.category = true;
    for (std::size_t i = 0; i < count; ++i) {
        out.labels.push_back(i < names.size() ? names[i] : std::to_string(i + 1));
        out.positions.push_back((static_cast<float>(i) + 0.5f) / static_cast<float>(count));
    }
}

path::Rgba8 inside_color(path::Rgba8 fill, path::Rgba8 dark) {
    const int luma = (fill.r * 299 + fill.g * 587 + fill.b * 114) / 1000;
    return luma > 150 ? dark : path::Rgba8{255, 255, 255, 255};
}

struct LabelSink {
    const ChartSpec& spec;
    const OptionsChartPalette& pal;
    const ChartTextContext& context;
    ChartTextPalette text;
    float width;
    float height;
    OptionsChartScene& scene;
    TextMetrics metrics;
    float px;
    float offset;

    void add(double value, float x, float baseline, ChartTextAnchor anchor, path::Rgba8 color) {
        std::string label = format_chart_label(value, spec.options.data_labels.format, 2);
        if (label.empty()) {
            return;
        }
        ChartTextRun run = chart_text_run(std::move(label), px, x, baseline, anchor, color);
        chart_text_clamp_x(*context.backend, run, width, 2.0f * context.scale);
        if (baseline - metrics.ascent < 0.0f || baseline + metrics.descent > height) {
            return;
        }
        scene.data_labels.push_back(std::move(run));
    }

    [[nodiscard]] float text_width(double value) const {
        return context.backend->width(format_chart_label(value, spec.options.data_labels.format, 2),
                                      px);
    }
};

// The margin the data labels need outside the plot, so a label above the tallest bar or point (or
// right of the longest horizontal bar) is not cut off at the raster edge.
void reserve_for_data_labels(const ChartSpec& spec, const OptionsChartScene& scene,
                             const ChartTextContext& context, ChartTextAxes& axes) {
    const ChartDataLabelsOptions& dl = spec.options.data_labels;
    if (!dl.enabled || context.backend == nullptr) {
        return;
    }
    const float scale = context.scale > 0.0f ? context.scale : 1.0f;
    const float px = dl.font_size * scale;
    const float gap = dl.offset * scale;
    const float line = context.backend->ascent(px) + context.backend->descent(px);
    if (spec.type != ChartType::Bar) {
        float lift = spec.options.markers.size * scale;
        for (const ChartScatterMark& m : scene.marks) {
            lift = std::max(lift, m.radius);
        }
        axes.top_reserve = line + gap + lift;
        return;
    }
    ChartDataLabelPosition position = dl.position;
    if (position == ChartDataLabelPosition::Auto) {
        position =
            spec.options.bar.stacked ? ChartDataLabelPosition::Center : ChartDataLabelPosition::End;
    }
    if (position != ChartDataLabelPosition::End) {
        return;
    }
    float widest = 0.0f;
    bool negative = false;
    for (const ChartBarRect& b : scene.bars) {
        negative = negative || b.value < 0.0;
        widest =
            std::max(widest, context.backend->width(format_chart_label(b.value, dl.format, 2), px));
    }
    if (spec.options.bar.horizontal) {
        axes.right_reserve = widest + gap;
    } else {
        axes.top_reserve = line + gap;
        axes.bottom_reserve = negative ? line + gap : 0.0f;
    }
}

void bar_labels(LabelSink& sink) {
    const ChartOptions& o = sink.spec.options;
    ChartDataLabelPosition position = o.data_labels.position;
    if (position == ChartDataLabelPosition::Auto) {
        position = o.bar.stacked ? ChartDataLabelPosition::Center : ChartDataLabelPosition::End;
    }
    const float mid = (sink.metrics.ascent - sink.metrics.descent) * 0.5f;
    for (const ChartBarRect& b : sink.scene.bars) {
        const Rect& r = b.rect;
        const bool positive = b.value >= 0.0;
        const path::Rgba8 fill = sink.pal.series[b.series % sink.pal.series.size()];
        const path::Rgba8 inside = inside_color(fill, sink.text.text);
        const bool fits = position == ChartDataLabelPosition::End ||
                          (sink.text_width(b.value) <= r.width && sink.metrics.line <= r.height);
        if (!fits) {
            continue;
        }
        if (!sink.scene.horizontal) {
            const float cx = r.x + r.width * 0.5f;
            switch (position) {
            case ChartDataLabelPosition::Center:
                sink.add(b.value, cx, r.y + r.height * 0.5f + mid, ChartTextAnchor::Middle, inside);
                break;
            case ChartDataLabelPosition::Base:
                sink.add(b.value, cx,
                         positive ? r.bottom() - sink.offset
                                  : r.y + sink.offset + sink.metrics.ascent,
                         ChartTextAnchor::Middle, inside);
                break;
            default:
                sink.add(b.value, cx,
                         positive ? r.y - sink.offset
                                  : r.bottom() + sink.offset + sink.metrics.ascent,
                         ChartTextAnchor::Middle, sink.text.text);
                break;
            }
        } else {
            const float cy = r.y + r.height * 0.5f + mid;
            switch (position) {
            case ChartDataLabelPosition::Center:
                sink.add(b.value, r.x + r.width * 0.5f, cy, ChartTextAnchor::Middle, inside);
                break;
            case ChartDataLabelPosition::Base:
                sink.add(b.value, positive ? r.x + sink.offset : r.right() - sink.offset, cy,
                         positive ? ChartTextAnchor::Start : ChartTextAnchor::End, inside);
                break;
            default:
                sink.add(b.value, positive ? r.right() + sink.offset : r.x - sink.offset, cy,
                         positive ? ChartTextAnchor::Start : ChartTextAnchor::End, sink.text.text);
                break;
            }
        }
    }
}

} // namespace

ChartTextPalette text_palette(const ChartOptions& options, const OptionsChartPalette& pal) {
    const bool dark = options.theme.mode == ChartThemeMode::Dark;
    ChartTextPalette t;
    t.text = dark ? path::Rgba8{226, 232, 240, 255} : path::Rgba8{15, 23, 42, 255};
    t.muted = dark ? path::Rgba8{148, 163, 184, 255} : path::Rgba8{71, 85, 105, 255};
    t.series = pal.series;
    return t;
}

ChartTextAxes chart_text_axes(const ChartSpec& spec, const OptionsChartScene& scene,
                              const ChartTextContext& context) {
    const ChartOptions& o = spec.options;
    if (scene.composed) {
        return composed_text_axes(spec, scene, context);
    }
    ChartTextAxes axes;
    const bool scatter = spec.type == ChartType::Scatter || spec.type == ChartType::Bubble;
    if (scatter) {
        numeric_axis(scene.x_ticks, scene.x_min, scene.x_max, o.xaxis.labels, false, axes.x);
        numeric_axis(scene.value_ticks, scene.value_min, scene.value_max, o.yaxis.labels, true,
                     axes.y);
    } else if (spec.type == ChartType::Bar && o.bar.horizontal) {
        numeric_axis(scene.value_ticks, scene.value_min, scene.value_max, o.xaxis.labels, false,
                     axes.x);
        category_axis(spec, scene.categories, axes.y);
    } else {
        category_axis(spec, scene.categories, axes.x);
        numeric_axis(scene.value_ticks, scene.value_min, scene.value_max, o.yaxis.labels, true,
                     axes.y);
    }
    reserve_for_data_labels(spec, scene, context, axes);
    return axes;
}

void add_text_overlays(OptionsChartScene& scene, const ChartSpec& spec,
                       const OptionsChartPalette& pal, const ChartTextContext& context,
                       std::uint32_t width, std::uint32_t height) {
    for (const ChartLegendSwatch& swatch : scene.text.swatches) {
        path::PathShape shape = solid(swatch.color);
        append_rounded_rect(shape.path, swatch.rect, {});
        scene.overlay.push_back(std::move(shape));
    }
    if (!scene.text.strikes.empty()) {
        path::PathShape strike = solid(text_palette(spec.options, pal).muted);
        for (const rendering::rhi::Rect& r : scene.text.strikes) {
            append_rounded_rect(strike.path, r, {});
        }
        scene.overlay.push_back(std::move(strike));
    }
    const ChartDataLabelsOptions& dl = spec.options.data_labels;
    if (!dl.enabled || context.backend == nullptr) {
        return;
    }
    const float scale = context.scale > 0.0f ? context.scale : 1.0f;
    LabelSink sink{spec,
                   pal,
                   context,
                   text_palette(spec.options, pal),
                   static_cast<float>(width),
                   static_cast<float>(height),
                   scene,
                   text_metrics(*context.backend, dl.font_size * scale),
                   dl.font_size * scale,
                   dl.offset * scale};
    const auto line_labels = [&] {
        const float lift = sink.offset + spec.options.markers.size * scale;
        for (std::size_t s = 0; s < scene.line_points.size(); ++s) {
            for (std::size_t i = 0; i < scene.line_points[s].size(); ++i) {
                const path::PointF p = scene.line_points[s][i];
                if (std::isfinite(p.y) && i < spec.series[s].data.size()) {
                    sink.add(spec.series[s].data[i], p.x, p.y - lift, ChartTextAnchor::Middle,
                             sink.text.text);
                }
            }
        }
    };
    if (scene.composed) { // columns and lines in one plot
        bar_labels(sink);
        line_labels();
    } else if (spec.type == ChartType::Bar) {
        bar_labels(sink);
    } else if (spec.type == ChartType::Line || spec.type == ChartType::Area) {
        line_labels();
    } else {
        for (std::size_t i = 0; i < scene.marks.size(); ++i) {
            const ChartScatterMark& m = scene.marks[i];
            const ChartSeriesSpec& s = spec.series[scene.mark_series[i]];
            if (m.index < s.points.size()) {
                sink.add(s.points[m.index].y, m.center.x, m.center.y - m.radius - sink.offset,
                         ChartTextAnchor::Middle, sink.text.text);
            }
        }
    }
}

} // namespace tessera::ui::chart::detail

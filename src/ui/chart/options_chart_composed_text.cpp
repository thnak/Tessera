// SPDX-License-Identifier: MIT
//
// Axis text of a composed options chart: the labels the layout places (category labels below, the
// left axis' ticks on the left), the further axes' labels and titles it leaves room for (right of
// the plot, above it for an opposite x axis), and the tick label runs that follow their tick while
// an axis rescales (docs/design/chart-axes-composition.md).

#include "chart_text_internal.hpp"
#include "options_chart_composed.hpp"

#include <algorithm>
#include <cmath>
#include <ranges>
#include <set>
#include <string>

namespace tessera::ui::chart::detail {

using rendering::rhi::Rect;

namespace {

constexpr float kGap = 4.0f; // between the plot, labels and titles, at scale 1

float scale_of(const ChartTextContext& c) noexcept {
    return c.scale > 0.0f ? c.scale : 1.0f;
}

std::string category_name(const ChartSpec& spec, std::size_t i) {
    const auto& names = spec.options.xaxis.categories;
    return i < names.size() ? names[i] : std::to_string(i + 1);
}

// Labels of axis `axis`, positions as fractions from the top of the plot (a vertical axis).
ChartAxisLabels vertical_labels(const ChartSpec& spec, const OptionsChartScene& scene,
                                std::size_t a) {
    const ChartAxis& axis = scene.axes[a];
    const ChartYAxisOptions& y = chart_y_axis_options(spec, a);
    ChartAxisLabels out;
    const int decimals = composed_tick_decimals(axis);
    for (const double t : axis.ticks) {
        out.labels.push_back(composed_tick_label(axis, y, t, decimals));
        out.positions.push_back(static_cast<float>(1.0 - axis.fraction(t)));
    }
    return out;
}

ChartAxisLabels category_labels(const ChartSpec& spec, const OptionsChartScene& scene) {
    ChartAxisLabels out;
    out.category = true;
    for (std::size_t c = 0; c < scene.categories; ++c) {
        out.labels.push_back(category_name(spec, c));
        out.positions.push_back(scene.category_frac[c]);
    }
    return out;
}

// One column of labels right of the plot.
struct Column {
    std::size_t axis = 0;
    float width = 0.0f; // from the plot edge, gaps included
    float labels_width = 0.0f;
    float title_line = 0.0f;
};

std::vector<Column> right_columns(const ChartSpec& spec, const OptionsChartScene& scene,
                                  const ChartTextContext& context) {
    std::vector<Column> out;
    if (scene.horizontal || context.backend == nullptr) {
        return out;
    }
    const float s = scale_of(context);
    for (std::size_t a = 0; a < scene.axes.size(); ++a) {
        const ChartYAxisOptions& y = chart_y_axis_options(spec, a);
        if (!axis_on_right(spec, a) || !y.show) {
            continue;
        }
        Column col;
        col.axis = a;
        const float px = y.labels.font_size * s;
        const ChartAxisLabels labels = vertical_labels(spec, scene, a);
        if (y.labels.show) {
            for (const std::string& text : labels.labels) {
                col.labels_width = std::max(col.labels_width, context.backend->width(text, px));
            }
        }
        if (!y.title.text.empty()) {
            const TextMetrics m = text_metrics(*context.backend, y.title.font_size * s);
            col.title_line = m.line;
        }
        col.width = kGap * s + col.labels_width +
                    (col.title_line > 0.0f ? kGap * s + col.title_line : 0.0f);
        out.push_back(col);
    }
    return out;
}

path::Rgba8 axis_color(const ChartSpec& spec, const OptionsChartPalette& pal,
                       const OptionsChartScene& scene, std::size_t axis, path::Rgba8 muted) {
    if (scene.axes.size() < 2) {
        return muted;
    }
    for (std::size_t s = 0; s < spec.series.size(); ++s) {
        if (scene.series_axis[s] == axis) {
            return composed_stroke_color(spec, pal, s);
        }
    }
    return muted;
}

} // namespace

int composed_tick_decimals(const ChartAxis& axis) {
    if (axis.scale != ChartAxisScale::Log) {
        return chart_tick_decimals(axis.ticks);
    }
    for (int d = 0; d <= 6; ++d) {
        const double k = std::pow(10.0, d);
        const bool exact = std::ranges::all_of(axis.ticks, [&](double t) {
            const double v = t * k;
            return std::fabs(v - std::nearbyint(v)) < 1e-9 * std::max(1.0, std::fabs(v));
        });
        if (exact) {
            return d;
        }
    }
    return 6;
}

std::string composed_tick_label(const ChartAxis&, const ChartYAxisOptions& options, double tick,
                                int decimals) {
    return format_chart_label(tick, options.labels.format, decimals);
}

ChartSpec composed_layout_spec(const ChartSpec& spec) {
    ChartSpec out = spec;
    const bool horizontal =
        spec.options.bar.horizontal && !spec.series.empty() &&
        std::ranges::all_of(
            std::views::iota(std::size_t{0}, spec.series.size()),
            [&](std::size_t i) { return chart_series_kind(spec, i) == ChartSeriesKind::Bar; });
    if (horizontal) {
        return out;
    }
    if (const auto left = left_axis(spec)) {
        out.options.yaxis = chart_y_axis_options(spec, *left);
    } else {
        out.options.yaxis.show = false;
    }
    if (spec.options.xaxis.opposite) {
        out.options.xaxis.show = false; // the labels and the title are drawn above the plot
    }
    return out;
}

ChartTextAxes composed_text_axes(const ChartSpec& spec, const OptionsChartScene& scene,
                                 const ChartTextContext& context) {
    const ChartOptions& o = spec.options;
    ChartTextAxes axes;
    const float s = scale_of(context);
    if (scene.horizontal) {
        const ChartAxis& axis = scene.axes.front();
        const int decimals = composed_tick_decimals(axis);
        for (const double t : axis.ticks) {
            axes.x.labels.push_back(composed_tick_label(axis, o.yaxis, t, decimals));
            axes.x.positions.push_back(static_cast<float>(axis.fraction(t)));
        }
        axes.y = category_labels(spec, scene);
    } else {
        axes.x = category_labels(spec, scene);
        if (const auto left = left_axis(spec)) {
            axes.y = vertical_labels(spec, scene, *left);
        }
    }
    for (const Column& col : right_columns(spec, scene, context)) {
        axes.right_reserve += col.width;
    }
    if (o.xaxis.opposite && o.xaxis.show && context.backend != nullptr && !scene.horizontal) {
        const TextMetrics m = text_metrics(*context.backend, o.xaxis.labels.font_size * s);
        axes.top_reserve += (o.xaxis.labels.show ? kGap * s + m.line : 0.0f);
        if (!o.xaxis.title.text.empty()) {
            axes.top_reserve +=
                kGap * s + text_metrics(*context.backend, o.xaxis.title.font_size * s).line;
        }
        axes.top_reserve += kGap * s;
    }
    if (o.data_labels.enabled && context.backend != nullptr) {
        const float px = o.data_labels.font_size * s;
        const float line = text_metrics(*context.backend, px).line;
        const float gap = o.data_labels.offset * s;
        if (scene.horizontal) {
            float widest = 0.0f;
            for (const ChartBarRect& b : scene.bars) {
                widest =
                    std::max(widest, context.backend->width(
                                         format_chart_label(b.value, o.data_labels.format, 2), px));
            }
            axes.right_reserve += widest + gap;
        } else {
            axes.top_reserve = std::max(axes.top_reserve, line + gap + o.markers.size * s);
            const bool negative = std::ranges::any_of(
                scene.bars, [](const ChartBarRect& b) { return b.value < 0.0; });
            axes.bottom_reserve = negative ? line + gap : 0.0f;
        }
    }
    return axes;
}

void composed_text_post_layout(OptionsChartScene& scene, const ChartSpec& spec,
                               const OptionsChartPalette& pal, const ChartTextContext& context,
                               std::uint32_t width, std::uint32_t height) {
    if (context.backend == nullptr || scene.text.plot.width <= 0.0f) {
        return;
    }
    const ChartOptions& o = spec.options;
    const ChartTextBackend& be = *context.backend;
    const float s = scale_of(context);
    const Rect& plot = scene.plot;
    const ChartTextPalette tp = text_palette(o, pal);
    std::vector<ChartTextRun>& runs = scene.text.runs;
    scene.tick_labels.clear();

    // Labels the layout placed for the left axis (or the bottom axis of horizontal bars): found by
    // their text, so a tween can move them.
    const auto register_layout_labels = [&](std::size_t axis_index, const ChartAxisLabels& labels,
                                            const ChartAxis& axis, bool left) {
        for (std::size_t i = 0; i < labels.labels.size() && i < axis.ticks.size(); ++i) {
            for (std::size_t r = 0; r < runs.size(); ++r) {
                const ChartTextRun& run = runs[r];
                const bool place = left ? (run.anchor == ChartTextAnchor::End && run.x < plot.x)
                                        : (run.anchor == ChartTextAnchor::Middle &&
                                           run.y > plot.bottom() && run.rotation == 0.0f);
                if (place && run.text == labels.labels[i]) {
                    scene.tick_labels.push_back({r, axis_index, axis.ticks[i]});
                    break;
                }
            }
        }
    };
    if (scene.horizontal) {
        const ChartAxis& axis = scene.axes.front();
        const int decimals = composed_tick_decimals(axis);
        ChartAxisLabels labels;
        for (const double t : axis.ticks) {
            labels.labels.push_back(composed_tick_label(axis, o.yaxis, t, decimals));
        }
        register_layout_labels(0, labels, axis, false);
        return;
    }
    if (const auto left = left_axis(spec)) {
        register_layout_labels(*left, vertical_labels(spec, scene, *left), scene.axes[*left], true);
    }

    // Right axes: labels (and the axis' own colour once there is more than one axis).
    float offset = 0.0f;
    bool first = true;
    for (const Column& col : right_columns(spec, scene, context)) {
        const ChartYAxisOptions& y = chart_y_axis_options(spec, col.axis);
        const ChartAxis& axis = scene.axes[col.axis];
        const path::Rgba8 color = axis_color(spec, pal, scene, col.axis, tp.muted);
        const float x0 = plot.right() + offset + kGap * s;
        if (y.labels.show) {
            const ChartAxisLabels labels = vertical_labels(spec, scene, col.axis);
            const AxisPlan plan = prepare_axis(be, labels, y.labels, y.show, s,
                                               0.4f * static_cast<float>(width), false);
            for (const std::size_t i : visible_labels(plan, false, y.labels.hide_overlapping,
                                                      plot.y, plot.height, 2.0f * s)) {
                const PreparedLabel& l = plan.labels[i];
                runs.push_back(
                    chart_text_run(l.text, plan.px, x0,
                                   plot.y + l.position * plot.height +
                                       (plan.metrics.ascent - plan.metrics.descent) * 0.5f,
                                   ChartTextAnchor::Start, color));
                scene.tick_labels.push_back({runs.size() - 1, col.axis, axis.ticks[i]});
            }
        }
        if (col.title_line > 0.0f) {
            const TextMetrics m = text_metrics(be, y.title.font_size * s);
            runs.push_back(chart_text_run(
                y.title.text, y.title.font_size * s, x0 + col.labels_width + kGap * s + m.descent,
                plot.y + plot.height * 0.5f, ChartTextAnchor::Middle, color, 90.0f));
        }
        if (!first) { // the first right axis shares the plot's own rule
            path::PathShape rule = solid(color);
            append_rounded_rect(rule.path, {x0 - kGap * s, plot.y, 1.0f, plot.height}, {});
            scene.overlay.push_back(std::move(rule));
        }
        first = false;
        offset += col.width;
    }

    // An opposite x axis: its labels and title above the plot.
    if (o.xaxis.opposite && o.xaxis.show) {
        float cursor = plot.y - kGap * s;
        if (o.xaxis.labels.show) {
            ChartAxisLabelOptions opts = o.xaxis.labels;
            opts.rotate = 0.0f;
            const ChartAxisLabels labels = category_labels(spec, scene);
            const AxisPlan plan = prepare_axis(be, labels, opts, true, s, plot.width, true);
            for (const std::size_t i :
                 visible_labels(plan, true, opts.hide_overlapping, plot.x, plot.width, 4.0f * s)) {
                const PreparedLabel& l = plan.labels[i];
                ChartTextRun run = chart_text_run(l.text, plan.px, plot.x + l.position * plot.width,
                                                  cursor - plan.metrics.descent,
                                                  ChartTextAnchor::Middle, tp.muted);
                chart_text_clamp_x(be, run, static_cast<float>(width), 2.0f * s);
                runs.push_back(std::move(run));
            }
            cursor -= plan.metrics.line + kGap * s;
        }
        if (!o.xaxis.title.text.empty()) {
            const TextMetrics m = text_metrics(be, o.xaxis.title.font_size * s);
            runs.push_back(chart_text_run(o.xaxis.title.text, o.xaxis.title.font_size * s,
                                          plot.x + plot.width * 0.5f, cursor - m.descent,
                                          ChartTextAnchor::Middle, tp.muted));
        }
    }
    (void)height;
}

std::vector<ChartTextRun> composed_moved_runs(const OptionsChartScene& scene,
                                              std::span<const ChartAxis> axes) {
    std::vector<ChartTextRun> out = scene.text.runs;
    std::set<std::size_t> removed;
    for (const ChartTickLabelRef& ref : scene.tick_labels) {
        if (ref.run >= out.size() || ref.axis >= axes.size() || ref.axis >= scene.axes.size()) {
            continue;
        }
        const ChartAxis& now = axes[ref.axis];
        if (!now.contains(ref.value)) {
            removed.insert(ref.run);
            continue;
        }
        const float delta = composed_value_pixel(scene, now, ref.value) -
                            composed_value_pixel(scene, scene.axes[ref.axis], ref.value);
        (scene.horizontal ? out[ref.run].x : out[ref.run].y) += delta;
    }
    for (auto it = removed.rbegin(); it != removed.rend(); ++it) {
        out.erase(out.begin() + static_cast<std::ptrdiff_t>(*it));
    }
    return out;
}

} // namespace tessera::ui::chart::detail

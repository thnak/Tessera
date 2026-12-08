// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_tooltip.hpp"
#include "tessera/ui/chart/stock_chart_text.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {
namespace {

using rendering::rhi::Rect;

constexpr float kLabelFont = 11.0f;
constexpr float kGap = 4.0f;

struct Fonts {
    const ChartTextBackend& backend;
    float scale;
    float px;
    float ascent;
    float line;
    float gap;
};

Fonts fonts_of(const ChartTextContext& context, float font_size) {
    const float scale = context.scale > 0.0f ? context.scale : 1.0f;
    const float px = font_size * scale;
    const float ascent = context.backend->ascent(px);
    return {*context.backend, scale, px, ascent, ascent + context.backend->descent(px),
            kGap * scale};
}

std::vector<std::string> price_texts(const StockChartSpec& spec, const StockChartScene& scene) {
    const ChartLabelFormat& format = spec.options.yaxis.labels.format;
    const int decimals = scene.price.log ? 2 : chart_tick_decimals(scene.price_ticks);
    std::vector<std::string> out;
    out.reserve(scene.price_ticks.size());
    for (const double t : scene.price_ticks) {
        out.push_back(format_chart_label(t, format, decimals));
    }
    return out;
}

bool price_labels_shown(const StockChartSpec& spec) {
    return spec.options.yaxis.show && spec.options.yaxis.labels.show;
}

float lowest_pane_bottom(const StockChartScene& scene) {
    float bottom = scene.price_plot.bottom();
    for (const Rect* pane : {&scene.volume_plot, &scene.rsi_plot, &scene.macd_plot}) {
        if (pane->width > 0.0f) {
            bottom = std::max(bottom, pane->bottom());
        }
    }
    return bottom;
}

double max_volume(const StockChartSpec& spec) {
    double out = 0.0;
    for (const StockBar& bar : spec.bars) {
        if (std::isfinite(bar.volume)) {
            out = std::max(out, bar.volume);
        }
    }
    return out;
}

struct Sink {
    const Fonts& f;
    std::vector<ChartTextRun>& runs;

    // A label vertically centred on y, right-aligned at x.
    void left_label(const std::string& text, float x, float y, rendering::path::Rgba8 color) {
        if (text.empty()) {
            return;
        }
        runs.push_back(chart_text_run(text, f.px, x, y + 0.5f * (f.ascent - (f.line - f.ascent)),
                                      ChartTextAnchor::End, color));
    }
};

void price_axis(const StockChartSpec& spec, const StockChartScene& scene, Sink& sink,
                const ChartTextPalette& palette) {
    if (!price_labels_shown(spec)) {
        return;
    }
    const Rect& plot = scene.price_plot;
    const std::vector<std::string> texts = price_texts(spec, scene);
    float last = -1.0e30f;
    for (std::size_t i = 0; i < texts.size(); ++i) {
        const float y = scene.price.y(scene.price_ticks[i]);
        if (y < plot.y - 1.0f || y > plot.bottom() + 1.0f || std::fabs(y - last) < sink.f.line) {
            continue;
        }
        last = y;
        sink.left_label(texts[i], plot.x - sink.f.gap, y, palette.muted);
    }
}

void aux_labels(const StockChartSpec& spec, const StockChartScene& scene, Sink& sink,
                const ChartTextPalette& palette) {
    const Fonts& f = sink.f;
    if (scene.volume_plot.width > 0.0f && price_labels_shown(spec)) {
        const double v = max_volume(spec);
        if (v > 0.0) {
            ChartLabelFormat compact;
            compact.number.compact = true;
            sink.runs.push_back(chart_text_run(
                format_chart_label(v, compact, 1), f.px, scene.volume_plot.x - f.gap,
                scene.volume_plot.y + f.ascent, ChartTextAnchor::End, palette.muted));
        }
    }
    const Rect& rsi = scene.rsi_plot;
    if (rsi.width > 0.0f && price_labels_shown(spec) && rsi.height >= 3.0f * f.line) {
        for (const double level : {70.0, 30.0}) {
            sink.left_label(std::to_string(static_cast<int>(level)), rsi.x - f.gap,
                            rsi.bottom() - static_cast<float>(level / 100.0) * rsi.height,
                            palette.muted);
        }
    }
    for (const StockIndicatorLines& line : scene.indicators) {
        const Rect* pane = line.spec.kind == StockIndicatorKind::Rsi    ? &rsi
                           : line.spec.kind == StockIndicatorKind::Macd ? &scene.macd_plot
                                                                        : nullptr;
        if (pane != nullptr && pane->width > 0.0f) {
            sink.runs.push_back(chart_text_run(stock_indicator_name(line.spec), f.px,
                                               pane->x + 2.0f * f.gap, pane->y + f.ascent + 1.0f,
                                               ChartTextAnchor::Start, palette.muted));
        }
    }
}

void legend(const StockChartScene& scene, Sink& sink, const ChartTextPalette& palette) {
    const Fonts& f = sink.f;
    float x = scene.price_plot.x + 2.0f * f.gap;
    const float y = scene.price_plot.y + f.ascent + f.gap;
    std::size_t color = 0;
    for (const StockIndicatorLines& line : scene.indicators) {
        const StockIndicatorKind kind = line.spec.kind;
        const std::size_t colors = kind == StockIndicatorKind::Macd ? 2U : 1U;
        const std::size_t mine = color;
        color += colors;
        if (kind == StockIndicatorKind::Rsi || kind == StockIndicatorKind::Macd ||
            palette.series.empty()) {
            continue;
        }
        const std::string name = stock_indicator_name(line.spec);
        const float width = f.backend.width(name, f.px);
        if (x + width > scene.price_plot.right() - f.gap) {
            break;
        }
        sink.runs.push_back(chart_text_run(name, f.px, x, y, ChartTextAnchor::Start,
                                           palette.series[mine % palette.series.size()]));
        x += width + 3.0f * f.gap;
    }
}

void time_axis(const StockChartSpec& spec, const StockChartScene& scene, Sink& sink,
               const ChartTextPalette& palette, std::uint32_t width) {
    const Fonts& f = sink.f;
    const float baseline = lowest_pane_bottom(scene) + f.gap + f.ascent;
    float right_edge = -1.0e30f;
    for (std::size_t i = 0; i < scene.time_ticks.size() && i < scene.time_tick_x.size(); ++i) {
        std::string text =
            chart_time_label(scene.time_ticks[i], spec.options.calendar.zone, scene.time_unit);
        if (text.empty()) {
            continue;
        }
        ChartTextRun run = chart_text_run(std::move(text), f.px, scene.time_tick_x[i], baseline,
                                          ChartTextAnchor::Middle, palette.muted);
        chart_text_clamp_x(f.backend, run, static_cast<float>(width), 2.0f * f.scale);
        const float w = f.backend.width(run.text, run.px);
        if (run.x - 0.5f * w < right_edge + 2.0f * f.gap) {
            continue;
        }
        right_edge = run.x + 0.5f * w;
        sink.runs.push_back(std::move(run));
    }
}

} // namespace

std::string stock_indicator_name(const StockIndicatorSpec& spec) {
    const StockIndicatorSpec s = stock_indicator_resolved(spec);
    switch (s.kind) {
    case StockIndicatorKind::Sma:
        return "SMA " + std::to_string(s.period);
    case StockIndicatorKind::Ema:
        return "EMA " + std::to_string(s.period);
    case StockIndicatorKind::Bollinger:
        return "Bollinger " + std::to_string(s.period) + " " + format_chart_value(s.deviations);
    case StockIndicatorKind::Rsi:
        return "RSI " + std::to_string(s.period);
    case StockIndicatorKind::Macd:
        return "MACD " + std::to_string(s.period) + " " + std::to_string(s.slow_period) + " " +
               std::to_string(s.signal_period);
    case StockIndicatorKind::Vwap:
        return "VWAP";
    }
    return {};
}

ChartTextPalette stock_chart_text_palette(const StockChartSpec& spec) {
    ChartTextPalette p = companion_text_palette(spec.options.theme.mode == ChartThemeMode::Dark);
    p.series = stock_chart_palette(spec.options).indicators;
    return p;
}

StockTextInset stock_chart_text_inset(const StockChartSpec& spec, const StockChartScene& probe,
                                      const ChartTextContext& context) {
    StockTextInset inset;
    if (context.backend == nullptr || probe.shapes.empty()) {
        return inset;
    }
    const Fonts f = fonts_of(context, kLabelFont);
    if (price_labels_shown(spec)) {
        float widest = 0.0f;
        for (const std::string& text : price_texts(spec, probe)) {
            widest = std::max(widest, f.backend.width(text, f.px));
        }
        ChartLabelFormat compact;
        compact.number.compact = true;
        widest = std::max(widest,
                          f.backend.width(format_chart_label(max_volume(spec), compact, 1), f.px));
        inset.left = std::ceil(widest + f.gap);
    }
    inset.bottom = std::ceil(f.line + f.gap);
    return inset;
}

std::vector<ChartTextRun> stock_chart_text_runs(const StockChartSpec& spec,
                                                const StockChartScene& scene,
                                                const ChartTextContext& context,
                                                const ChartTextPalette& palette,
                                                std::uint32_t width) {
    std::vector<ChartTextRun> runs;
    if (context.backend == nullptr || scene.shapes.empty()) {
        return runs;
    }
    const Fonts f = fonts_of(context, kLabelFont);
    Sink sink{f, runs};
    price_axis(spec, scene, sink, palette);
    aux_labels(spec, scene, sink, palette);
    legend(scene, sink, palette);
    time_axis(spec, scene, sink, palette, width);
    return runs;
}

std::vector<std::string> stock_readout_lines(const StockReadout& r, const StockChartSpec& spec) {
    std::vector<std::string> lines;
    lines.push_back(chart_date_time_text(r.time, spec.options.calendar.zone));
    lines.push_back("O " + format_chart_value(r.open) + "  H " + format_chart_value(r.high));
    lines.push_back("L " + format_chart_value(r.low) + "  C " + format_chart_value(r.close));
    ChartLabelFormat compact;
    compact.number.compact = true;
    const std::string sign = r.change >= 0.0 ? "+" : "";
    lines.push_back("Vol " + format_chart_label(r.volume, compact, 1) + "  " + sign +
                    format_chart_value(r.change) + " (" + sign +
                    format_chart_value(std::round(r.change_percent * 100.0) / 100.0) + "%)");
    return lines;
}

} // namespace tessera::ui::chart

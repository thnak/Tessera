// SPDX-License-Identifier: MIT
//
// Interaction overlay shapes: crosshair (a line, or a band on a bar chart), hover markers, brush
// selection and the reset-zoom button. The tooltip box is chart_overlay_tooltip.cpp.

#include "chart_overlay_internal.hpp"
#include "options_chart_internal.hpp"
#include "tessera/ui/chart/chart_shape.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

using rendering::path::PointF;
using rendering::path::Rgba8;
using rendering::rhi::Rect;

namespace detail {

OverlayTheme overlay_theme(const ChartOptions& options) {
    OverlayTheme t;
    t.dark = options.theme.mode == ChartThemeMode::Dark;
    t.text = t.dark ? Rgba8{226, 232, 240, 255} : Rgba8{15, 23, 42, 255};
    t.muted = t.dark ? Rgba8{148, 163, 184, 255} : Rgba8{71, 85, 105, 255};
    t.surface = t.dark ? Rgba8{30, 41, 59, 246} : Rgba8{255, 255, 255, 246};
    t.border = t.dark ? Rgba8{71, 85, 105, 255} : Rgba8{203, 213, 225, 255};
    t.accent = t.dark ? Rgba8{96, 165, 250, 255} : Rgba8{37, 99, 235, 255};
    t.shadow = Rgba8{0, 0, 0, t.dark ? std::uint8_t{90} : std::uint8_t{38}};
    return t;
}

path::PathShape filled(Rgba8 color, const Rect& rect, float radius) {
    path::PathShape shape = solid(color);
    append_rounded_rect(shape.path, rect, {radius, radius, radius, radius});
    return shape;
}

} // namespace detail

namespace {

using detail::OverlayTheme;

float scale_of(const ChartTextContext& text) {
    return text.scale > 0.0f ? text.scale : 1.0f;
}

void crosshair(ChartOverlayDraw& out, const ChartSpec& spec, const OptionsChartScene& scene,
               const ChartCrosshair& c, const OverlayTheme& theme, float s) {
    const Rect& plot = scene.plot;
    Rgba8 line = theme.muted;
    line.a = 150;
    if (spec.type == ChartType::Bar && scene.categories > 0) {
        // A bar chart highlights the whole category band instead of a hairline through the bars.
        Rgba8 band = theme.muted;
        band.a = 40;
        const auto n = static_cast<float>(scene.categories);
        if (c.vertical && !scene.horizontal) {
            const float w = plot.width / n;
            out.shapes.push_back(detail::filled(band, {c.x - w * 0.5f, plot.y, w, plot.height}, 0));
        } else if (c.horizontal && scene.horizontal) {
            const float h = plot.height / n;
            out.shapes.push_back(detail::filled(band, {plot.x, c.y - h * 0.5f, plot.width, h}, 0));
        }
        if (!spec.options.xaxis.crosshair.enabled && !spec.options.yaxis.crosshair.enabled) {
            return;
        }
    }
    path::PathShape shape = detail::solid(line);
    const float t = std::max(1.0f, std::round(s));
    if (c.vertical) {
        append_rounded_rect(shape.path, {std::floor(c.x - t * 0.5f), plot.y, t, plot.height}, {});
    }
    if (c.horizontal) {
        append_rounded_rect(shape.path, {plot.x, std::floor(c.y - t * 0.5f), plot.width, t}, {});
    }
    if (!shape.path.segments.empty()) {
        out.shapes.push_back(std::move(shape));
    }
}

void markers(ChartOverlayDraw& out, const ChartOverlayModel& model, const OverlayTheme& theme,
             float s) {
    for (const ChartOverlayMarker& m : model.markers) {
        const float r = m.radius;
        path::PathShape ring = detail::solid(theme.surface);
        append_marker(ring.path, ChartMarkerShape::Circle, m.center, r + 1.5f * s);
        path::PathShape dot = detail::solid(m.color);
        append_marker(dot.path, ChartMarkerShape::Circle, m.center, r);
        out.shapes.push_back(std::move(ring));
        out.shapes.push_back(std::move(dot));
    }
}

void selection(ChartOverlayDraw& out, const OptionsChartScene& scene,
               const std::pair<float, float>& range, const OverlayTheme& theme, float s) {
    const Rect& plot = scene.plot;
    const float lo =
        std::clamp(std::min(range.first, range.second), scene.horizontal ? plot.y : plot.x,
                   scene.horizontal ? plot.bottom() : plot.right());
    const float hi =
        std::clamp(std::max(range.first, range.second), scene.horizontal ? plot.y : plot.x,
                   scene.horizontal ? plot.bottom() : plot.right());
    if (!(hi > lo)) {
        return;
    }
    const auto box = [&](float a, float b) {
        return scene.horizontal ? Rect{plot.x, a, plot.width, b - a}
                                : Rect{a, plot.y, b - a, plot.height};
    };
    Rgba8 wash = theme.accent;
    wash.a = theme.dark ? 56 : 40;
    out.shapes.push_back(detail::filled(wash, box(lo, hi), 0));
    const float edge = std::max(1.0f, std::round(s));
    path::PathShape edges = detail::solid(theme.accent);
    append_rounded_rect(edges.path, box(lo, lo + edge), {});
    append_rounded_rect(edges.path, box(hi - edge, hi), {});
    out.shapes.push_back(std::move(edges));
    // Grips: a short bar centred on each edge.
    const float grip_long = std::min(plot.height, plot.width) * 0.25f;
    const float grip_wide = 4.0f * s;
    path::PathShape grips = detail::solid(theme.accent);
    for (const float at : {lo, hi}) {
        const Rect g = scene.horizontal ? Rect{plot.x + plot.width * 0.5f - grip_long * 0.5f,
                                               at - grip_wide * 0.5f, grip_long, grip_wide}
                                        : Rect{at - grip_wide * 0.5f,
                                               plot.y + plot.height * 0.5f - grip_long * 0.5f,
                                               grip_wide, grip_long};
        append_rounded_rect(grips.path, g, {2.0f * s, 2.0f * s, 2.0f * s, 2.0f * s});
    }
    out.shapes.push_back(std::move(grips));
}

void reset_button(ChartOverlayDraw& out, const ChartSpec& spec, const OptionsChartScene& scene,
                  const ChartOverlayModel& model, const ChartTextContext& text,
                  const OverlayTheme& theme) {
    const Rect box = chart_reset_button_rect(spec, scene, text);
    if (!(box.width > 0.0f)) {
        return;
    }
    const float s = scale_of(text);
    out.reset_button = box;
    const Rect inner{box.x + 1.0f, box.y + 1.0f, box.width - 2.0f, box.height - 2.0f};
    out.shapes.push_back(
        detail::filled(model.reset_hot ? theme.accent : theme.border, box, 4.0f * s));
    out.shapes.push_back(detail::filled(theme.surface, inner, 3.0f * s));
    if (model.reset_hot) {
        Rgba8 wash = theme.accent;
        wash.a = 40;
        out.shapes.push_back(detail::filled(wash, inner, 3.0f * s));
    }
    const float px = detail::kResetPx * s;
    const float baseline =
        box.y + (box.height - (text.backend->ascent(px) + text.backend->descent(px))) * 0.5f +
        text.backend->ascent(px);
    out.runs.push_back(chart_text_run(kChartResetLabel, px, box.x + box.width * 0.5f, baseline,
                                      ChartTextAnchor::Middle,
                                      model.reset_hot ? theme.accent : theme.text));
}

bool same_point(PointF a, PointF b) noexcept {
    return a.x == b.x && a.y == b.y;
}

} // namespace

bool same_chart_overlay(const ChartOverlayModel& a, const ChartOverlayModel& b) noexcept {
    if (a.zoomed != b.zoomed || a.reset_hot != b.reset_hot || a.selection != b.selection ||
        a.markers.size() != b.markers.size() || a.tooltip.visible != b.tooltip.visible) {
        return false;
    }
    for (std::size_t i = 0; i < a.markers.size(); ++i) {
        const ChartOverlayMarker& x = a.markers[i];
        const ChartOverlayMarker& y = b.markers[i];
        if (!same_point(x.center, y.center) || x.radius != y.radius || x.color.r != y.color.r ||
            x.color.g != y.color.g || x.color.b != y.color.b || x.color.a != y.color.a) {
            return false;
        }
    }
    if (!a.tooltip.visible) {
        return true;
    }
    const ChartTooltip& x = a.tooltip;
    const ChartTooltip& y = b.tooltip;
    if (x.title != y.title || !same_point(x.position, y.position) ||
        x.crosshair.vertical != y.crosshair.vertical ||
        x.crosshair.horizontal != y.crosshair.horizontal || x.crosshair.x != y.crosshair.x ||
        x.crosshair.y != y.crosshair.y || x.entries.size() != y.entries.size()) {
        return false;
    }
    for (std::size_t i = 0; i < x.entries.size(); ++i) {
        if (x.entries[i].series_name != y.entries[i].series_name ||
            x.entries[i].value_text != y.entries[i].value_text ||
            x.entries[i].color.r != y.entries[i].color.r ||
            x.entries[i].color.g != y.entries[i].color.g ||
            x.entries[i].color.b != y.entries[i].color.b) {
            return false;
        }
    }
    return true;
}

Rect chart_reset_button_rect(const ChartSpec&, const OptionsChartScene& scene,
                             const ChartTextContext& text) {
    if (text.backend == nullptr || !(scene.plot.width > 0.0f) || !(scene.plot.height > 0.0f)) {
        return {};
    }
    const float s = scale_of(text);
    const float px = detail::kResetPx * s;
    const float w = text.backend->width(kChartResetLabel, px) + 2.0f * 8.0f * s;
    const float h = text.backend->ascent(px) + text.backend->descent(px) + 2.0f * 4.0f * s;
    if (w + 12.0f * s > scene.plot.width || h + 12.0f * s > scene.plot.height) {
        return {};
    }
    return {scene.plot.right() - w - 6.0f * s, scene.plot.y + 6.0f * s, w, h};
}

std::optional<std::size_t> chart_legend_hit(const OptionsChartScene& scene,
                                            PointF pointer) noexcept {
    for (const ChartLegendHit& hit : scene.text.legend_hits) {
        if (hit.rect.contains(pointer.x, pointer.y)) {
            return hit.series;
        }
    }
    return std::nullopt;
}

ChartOverlayDraw build_chart_overlay(const ChartSpec& spec, const OptionsChartScene& scene,
                                     const ChartOverlayModel& model, const ChartTextContext& text,
                                     std::uint32_t width, std::uint32_t height) {
    ChartOverlayDraw out;
    if (!(scene.plot.width > 0.0f) || !(scene.plot.height > 0.0f)) {
        return out;
    }
    const OverlayTheme theme = detail::overlay_theme(spec.options);
    const float s = scale_of(text);
    if (model.selection) {
        selection(out, scene, *model.selection, theme, s);
    }
    if (model.tooltip.visible) {
        crosshair(out, spec, scene, model.tooltip.crosshair, theme, s);
    }
    markers(out, model, theme, s);
    if (model.tooltip.visible && text.backend != nullptr) {
        detail::tooltip_box(out, model.tooltip, text, theme, static_cast<float>(width),
                            static_cast<float>(height));
    }
    if (model.tooltip.visible && text.backend != nullptr &&
        (spec.options.xaxis.crosshair.enabled || spec.options.yaxis.crosshair.enabled)) {
        detail::axis_crosshair_tags(out, spec, scene, model.tooltip, text, theme,
                                    static_cast<float>(width), static_cast<float>(height));
    }
    if (model.zoomed) {
        reset_button(out, spec, scene, model, text, theme);
    }
    return out;
}

} // namespace tessera::ui::chart

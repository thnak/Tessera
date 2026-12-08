// SPDX-License-Identifier: MIT

#include "chart_overlay_internal.hpp"
#include "options_chart_internal.hpp"
#include "tessera/ui/chart/chart_annotation_layout.hpp"
#include "tessera/ui/chart/chart_curve.hpp"
#include "tessera/ui/chart/chart_shape.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <iterator>
#include <utility>

namespace tessera::ui::chart {
namespace {

using path::PointF;
using path::Rgba8;
using rendering::rhi::Rect;

// Where data coordinates land on the plot of a built scene.
struct Axes {
    const ChartSpec& spec;
    const OptionsChartScene& scene;
    bool numeric_x = false;
    bool value_vertical = true;

    Axes(const ChartSpec& s, const OptionsChartScene& sc)
        : spec(s),
          scene(sc),
          numeric_x(s.type == ChartType::Scatter || s.type == ChartType::Bubble),
          value_vertical(!(s.type == ChartType::Bar && s.options.bar.horizontal)) {}

    // Pixel along the value axis for a value inside the domain (the domain bounds included).
    [[nodiscard]] std::optional<float> value(double v) const {
        const double slack = (scene.value_max - scene.value_min) * 1e-9;
        if (!std::isfinite(v) || v < scene.value_min - slack || v > scene.value_max + slack) {
            return std::nullopt;
        }
        return value_clamped(v);
    }
    [[nodiscard]] float value_clamped(double v) const {
        return value_vertical ? detail::pixel_of(v, scene.value_min, scene.value_max,
                                                 scene.plot.bottom(), scene.plot.y)
                              : detail::pixel_of(v, scene.value_min, scene.value_max, scene.plot.x,
                                                 scene.plot.right());
    }
    // The position index of a category by name, or the numeric position itself.
    [[nodiscard]] std::optional<double> index_of(double x, const std::string& category) const {
        if (category.empty()) {
            return std::isfinite(x) ? std::optional<double>(x) : std::nullopt;
        }
        const auto& names = spec.options.xaxis.categories;
        const auto found = std::ranges::find(names, category);
        if (found == names.end()) {
            return std::nullopt;
        }
        return static_cast<double>(std::distance(names.begin(), found));
    }
    [[nodiscard]] float position_clamped(double p) const {
        if (numeric_x) {
            return detail::pixel_of(p, scene.x_min, scene.x_max, scene.plot.x, scene.plot.right());
        }
        const double n = static_cast<double>(std::max<std::size_t>(scene.categories, 1));
        const double f = std::clamp((p + 0.5) / n, 0.0, 1.0);
        return value_vertical ? scene.plot.x + static_cast<float>(f) * scene.plot.width
                              : scene.plot.y + static_cast<float>(f) * scene.plot.height;
    }
    [[nodiscard]] std::optional<float> position(double x, const std::string& category) const {
        const auto p = index_of(x, category);
        if (!p) {
            return std::nullopt;
        }
        const double lo = numeric_x ? scene.x_min : -0.5;
        const double hi =
            numeric_x ? scene.x_max
                      : static_cast<double>(std::max<std::size_t>(scene.categories, 1)) - 0.5;
        if (*p < lo - 1e-9 || *p > hi + 1e-9) {
            return std::nullopt;
        }
        return position_clamped(*p);
    }
    // True when the position axis runs horizontally (so an x annotation is a vertical rule).
    [[nodiscard]] bool position_horizontal() const {
        return numeric_x || value_vertical;
    }
};

struct Colors {
    detail::OverlayTheme theme;
    Rgba8 line;
    Rgba8 band;
};

Colors colors_of(const ChartSpec& spec) {
    Colors c{detail::overlay_theme(spec.options), {}, {}};
    c.line = c.theme.text;
    c.line.a = 200;
    c.band = c.theme.accent;
    return c;
}

// A rule across the plot: a thin rectangle, cut into dashes when asked. `horizontal` rules run
// along x at pixel `at` (y); vertical rules run along y at pixel `at` (x).
void add_rule(path::Path& out, const Rect& plot, bool horizontal, float at, float width,
              const std::vector<float>& dash_array) {
    const std::vector<float> pattern = chart_dash_pattern(dash_array);
    const float w = std::max(width, 0.0f);
    if (!(w > 0.0f)) {
        return;
    }
    const float start = std::round(at - w * 0.5f);
    const float length = horizontal ? plot.width : plot.height;
    for (const ChartDashSpan& span : dash_spans(length, pattern)) {
        const float l = span.to - span.from;
        append_rounded_rect(out,
                            horizontal ? Rect{plot.x + span.from, start, l, w}
                                       : Rect{start, plot.y + span.from, w, l},
                            {});
    }
}

} // namespace

void layout_chart_annotation_geometry(OptionsChartScene& scene, const ChartSpec& spec,
                                      const OptionsChartPalette&) {
    const ChartAnnotations& a = spec.options.annotations;
    scene.annotations = {};
    if (a.empty() || scene.shapes.empty() || !(scene.plot.width > 0.0f)) {
        return;
    }
    const Axes ax(spec, scene);
    const Colors colors = colors_of(spec);
    const Rect& plot = scene.plot;

    std::vector<path::PathShape> bands;
    const auto add_band = [&](const ChartBandAnnotation& b, bool along_value) {
        double lo = std::min(b.from, b.to);
        double hi = std::max(b.from, b.to);
        float p1 = 0.0f;
        float p2 = 0.0f;
        if (along_value) {
            lo = std::max(lo, scene.value_min);
            hi = std::min(hi, scene.value_max);
            if (!(hi > lo)) {
                return;
            }
            p1 = ax.value_clamped(lo);
            p2 = ax.value_clamped(hi);
        } else {
            p1 = ax.position_clamped(lo);
            p2 = ax.position_clamped(hi);
        }
        const float from = std::min(p1, p2);
        const float len = std::fabs(p2 - p1);
        if (!(len > 0.0f)) {
            return;
        }
        // A value band spans the plot across the value axis; a position band across the other.
        const bool horizontal_band = along_value == ax.value_vertical;
        const Rect r = horizontal_band ? Rect{plot.x, from, plot.width, len}
                                       : Rect{from, plot.y, len, plot.height};
        path::PathShape shape =
            detail::solid(detail::with_opacity(b.color.value_or(colors.band), b.opacity));
        append_rounded_rect(shape.path, r, {});
        bands.push_back(std::move(shape));
    };
    const std::size_t cap = kMaxChartAnnotationsPerKind;
    for (std::size_t i = 0; i < std::min(a.y_bands.size(), cap); ++i) {
        add_band(a.y_bands[i], true);
    }
    for (std::size_t i = 0; i < std::min(a.x_bands.size(), cap); ++i) {
        add_band(a.x_bands[i], false);
    }
    const std::size_t at = std::min(scene.static_shapes, scene.shapes.size());
    scene.shapes.insert(scene.shapes.begin() + static_cast<std::ptrdiff_t>(at),
                        std::make_move_iterator(bands.begin()),
                        std::make_move_iterator(bands.end()));
    scene.static_shapes = at + bands.size();

    const auto add_line = [&](const ChartLineAnnotation& l, bool value_line) {
        const std::optional<float> pos =
            value_line ? ax.value(l.at) : ax.position(l.at, l.category);
        if (!pos) {
            return;
        }
        const bool horizontal_rule = value_line == ax.value_vertical;
        path::PathShape shape = detail::solid(l.color.value_or(colors.line));
        add_rule(shape.path, plot, horizontal_rule, *pos, l.width, l.dash_array);
        if (!shape.path.segments.empty()) {
            scene.annotations.over.push_back(std::move(shape));
        }
    };
    for (std::size_t i = 0; i < std::min(a.y_lines.size(), cap); ++i) {
        add_line(a.y_lines[i], true);
    }
    for (std::size_t i = 0; i < std::min(a.x_lines.size(), cap); ++i) {
        add_line(a.x_lines[i], false);
    }
    for (std::size_t i = 0; i < std::min(a.points.size(), cap); ++i) {
        const ChartPointAnnotation& p = a.points[i];
        const auto pos = ax.position(p.x, p.category);
        const auto val = ax.value(p.y);
        if (!pos || !val) {
            continue;
        }
        const PointF c = ax.value_vertical ? PointF{*pos, *val} : PointF{*val, *pos};
        path::PathShape ring = detail::solid(colors.theme.surface);
        append_marker(ring.path, p.shape, c, p.size + 1.5f);
        path::PathShape glyph = detail::solid(p.color.value_or(colors.theme.accent));
        append_marker(glyph.path, p.shape, c, p.size);
        scene.annotations.over.push_back(std::move(ring));
        scene.annotations.over.push_back(std::move(glyph));
    }
}

namespace {

struct LabelCtx {
    ChartAnnotationDraw& draw;
    const ChartTextContext& text;
    const Colors& colors;
    const Rect& plot;
    float scale;
};

// One label: a plate (when asked) and the run, kept inside the plot. (x, baseline) is where the run
// wants to start (Start), end (End) or centre (Middle).
void add_label(LabelCtx& c, const ChartAnnotationLabel& l, float x, float baseline,
               ChartTextAnchor anchor) {
    if (l.text.empty() || c.text.backend == nullptr) {
        return;
    }
    const float px = l.font_size * c.scale;
    const float w = c.text.backend->width(l.text, px);
    const float pad = 3.0f * c.scale;
    float left = anchor == ChartTextAnchor::Start    ? x
                 : anchor == ChartTextAnchor::Middle ? x - w * 0.5f
                                                     : x - w;
    left = std::min(left, c.plot.right() - pad - w);
    left = std::max(left, c.plot.x + pad);
    if (l.background) {
        const float asc = c.text.backend->ascent(px);
        const float desc = c.text.backend->descent(px);
        path::PathShape plate = detail::solid(c.colors.theme.surface);
        append_rounded_rect(
            plate.path, {left - pad, baseline - asc - pad * 0.5f, w + 2.0f * pad, asc + desc + pad},
            {2.0f * c.scale, 2.0f * c.scale, 2.0f * c.scale, 2.0f * c.scale});
        c.draw.over.push_back(std::move(plate));
    }
    c.draw.runs.push_back(chart_text_run(l.text, px, left, baseline, ChartTextAnchor::Start,
                                         l.color.value_or(c.colors.theme.text)));
}

ChartTextAnchor anchor_of(ChartAnnotationAlign a) {
    return a == ChartAnnotationAlign::Start    ? ChartTextAnchor::Start
           : a == ChartAnnotationAlign::Center ? ChartTextAnchor::Middle
                                               : ChartTextAnchor::End;
}

// Along a horizontal edge: the run sits on the edge (above it) at the aligned x.
void label_on_hline(LabelCtx& c, const ChartAnnotationLabel& l, float y, bool below) {
    const float px = l.font_size * c.scale;
    const float asc = c.text.backend->ascent(px);
    const float pad = 4.0f * c.scale;
    const float x = l.align == ChartAnnotationAlign::Start    ? c.plot.x + pad
                    : l.align == ChartAnnotationAlign::Center ? c.plot.x + c.plot.width * 0.5f
                                                              : c.plot.right() - pad;
    float baseline = below ? y + asc + pad * 0.75f : y - pad * 0.75f;
    if (!below && baseline - asc < c.plot.y) {
        baseline = y + asc + pad * 0.75f; // no room above: sit under the line
    }
    add_label(c, l, x, baseline, anchor_of(l.align));
}

// Along a vertical edge: the run sits right of the edge (left when there is no room), at the
// aligned height.
void label_on_vline(LabelCtx& c, const ChartAnnotationLabel& l, float x) {
    const float px = l.font_size * c.scale;
    const float asc = c.text.backend->ascent(px);
    const float pad = 4.0f * c.scale;
    const float w = c.text.backend->width(l.text, px);
    const float baseline = l.align == ChartAnnotationAlign::Start ? c.plot.y + asc + pad
                           : l.align == ChartAnnotationAlign::Center
                               ? c.plot.y + c.plot.height * 0.5f
                               : c.plot.bottom() - pad;
    if (x + pad + w + pad > c.plot.right()) {
        add_label(c, l, x - pad, baseline, ChartTextAnchor::End);
    } else {
        add_label(c, l, x + pad, baseline, ChartTextAnchor::Start);
    }
}

} // namespace

void layout_chart_annotation_text(OptionsChartScene& scene, const ChartSpec& spec,
                                  const ChartTextContext& text) {
    const ChartAnnotations& a = spec.options.annotations;
    scene.annotations.runs.clear();
    scene.annotations.images.clear();
    if (a.empty() || scene.shapes.empty() || !(scene.plot.width > 0.0f)) {
        return;
    }
    const float scale = text.scale > 0.0f ? text.scale : 1.0f;
    const Axes ax(spec, scene);
    const Colors colors = colors_of(spec);
    const std::size_t cap = kMaxChartAnnotationsPerKind;
    // Images first: they need no backend.
    for (std::size_t i = 0; i < std::min(a.images.size(), cap); ++i) {
        const ChartImageAnnotation& m = a.images[i];
        if (m.bitmap != nullptr) {
            scene.annotations.images.push_back(
                {{m.x * scale, m.y * scale, m.width * scale, m.height * scale}, m.bitmap});
        }
    }
    if (text.backend == nullptr) {
        return;
    }
    LabelCtx c{scene.annotations, text, colors, scene.plot, scale};
    const auto lines = [&](const std::vector<ChartLineAnnotation>& list, bool value_line) {
        for (std::size_t i = 0; i < std::min(list.size(), cap); ++i) {
            const ChartLineAnnotation& l = list[i];
            const std::optional<float> pos =
                value_line ? ax.value(l.at) : ax.position(l.at, l.category);
            if (!pos) {
                continue;
            }
            if (value_line == ax.value_vertical) {
                label_on_hline(c, l.label, *pos, false);
            } else {
                label_on_vline(c, l.label, *pos);
            }
        }
    };
    lines(a.y_lines, true);
    lines(a.x_lines, false);
    const auto bands = [&](const std::vector<ChartBandAnnotation>& list, bool value_band) {
        for (std::size_t i = 0; i < std::min(list.size(), cap); ++i) {
            const ChartBandAnnotation& b = list[i];
            const double lo = std::min(b.from, b.to);
            const double hi = std::max(b.from, b.to);
            if (value_band) {
                if (!(std::min(hi, scene.value_max) > std::max(lo, scene.value_min))) {
                    continue;
                }
            }
            const float edge = value_band ? ax.value_clamped(std::min(hi, scene.value_max))
                                          : ax.position_clamped(lo);
            if (value_band == ax.value_vertical) {
                label_on_hline(c, b.label, edge, true); // the top edge of the band, text inside
            } else {
                label_on_vline(c, b.label, edge);
            }
        }
    };
    bands(a.y_bands, true);
    bands(a.x_bands, false);
    for (std::size_t i = 0; i < std::min(a.points.size(), cap); ++i) {
        const ChartPointAnnotation& p = a.points[i];
        const auto pos = ax.position(p.x, p.category);
        const auto val = ax.value(p.y);
        if (!pos || !val || p.label.text.empty()) {
            continue;
        }
        const PointF pt = ax.value_vertical ? PointF{*pos, *val} : PointF{*val, *pos};
        const float px = p.label.font_size * scale;
        const float w = text.backend->width(p.label.text, px);
        const float gap = (p.size + 5.0f) * scale;
        const bool flip = pt.x + gap + w > scene.plot.right();
        add_label(c, p.label, flip ? pt.x - gap : pt.x + gap, pt.y - gap * 0.5f,
                  flip ? ChartTextAnchor::End : ChartTextAnchor::Start);
    }
    for (std::size_t i = 0; i < std::min(a.texts.size(), cap); ++i) {
        const ChartTextAnnotation& t = a.texts[i];
        if (!t.text.empty()) {
            scene.annotations.runs.push_back(
                chart_text_run(t.text, t.font_size * scale, t.x * scale, t.y * scale,
                               anchor_of(t.align), t.color.value_or(colors.theme.text)));
        }
    }
}

std::string describe_chart_annotations(const ChartSpec& spec) {
    const ChartAnnotations& a = spec.options.annotations;
    std::vector<std::string> items;
    const auto named = [](const std::string& label) {
        return label.empty() ? std::string() : " (" + label + ")";
    };
    for (const ChartLineAnnotation& l : a.y_lines) {
        items.push_back(std::format("line at {:g}{}", l.at, named(l.label.text)));
    }
    for (const ChartLineAnnotation& l : a.x_lines) {
        items.push_back(
            l.category.empty()
                ? std::format("vertical line at {:g}{}", l.at, named(l.label.text))
                : std::format("vertical line at {}{}", l.category, named(l.label.text)));
    }
    for (const ChartBandAnnotation& b : a.y_bands) {
        items.push_back(std::format("range {:g} to {:g}{}", std::min(b.from, b.to),
                                    std::max(b.from, b.to), named(b.label.text)));
    }
    for (const ChartBandAnnotation& b : a.x_bands) {
        items.push_back(std::format("span {:g} to {:g}{}", std::min(b.from, b.to),
                                    std::max(b.from, b.to), named(b.label.text)));
    }
    for (const ChartPointAnnotation& p : a.points) {
        items.push_back(std::format("point {:g}, {:g}{}", p.x, p.y, named(p.label.text)));
    }
    for (const ChartTextAnnotation& t : a.texts) {
        items.push_back("note: " + t.text);
    }
    for (const ChartImageAnnotation& m : a.images) {
        items.push_back("image" + named(m.alt));
    }
    if (items.empty()) {
        return {};
    }
    std::string out = " Annotations: ";
    for (std::size_t i = 0; i < items.size(); ++i) {
        out += (i == 0 ? "" : "; ") + items[i];
    }
    return out + ".";
}

} // namespace tessera::ui::chart

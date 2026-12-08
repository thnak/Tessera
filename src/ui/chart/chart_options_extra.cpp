// SPDX-License-Identifier: MIT
//
// Validation of the option groups added after the first record: states, annotations, the empty
// states, responsive rules and the spring easing. Called from validate_chart_options.

#include "tessera/ui/chart/chart_options.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <string>
#include <utility>

namespace tessera::ui::chart::detail {
namespace {

struct Out {
    std::vector<ChartDiagnostic>& list;
    void add(ChartDiagnosticSeverity severity, std::string code, std::string path,
             std::string message) {
        list.push_back({severity, std::move(code), std::move(path), std::move(message)});
    }
    void error(std::string code, std::string path, std::string message) {
        add(ChartDiagnosticSeverity::Error, std::move(code), std::move(path), std::move(message));
    }
    void warning(std::string code, std::string path, std::string message) {
        add(ChartDiagnosticSeverity::Warning, std::move(code), std::move(path), std::move(message));
    }
};

bool unit(float v) noexcept {
    return std::isfinite(v) && v >= 0.0f && v <= 1.0f;
}

bool in_range(float v, float lo, float hi) noexcept {
    return std::isfinite(v) && v >= lo && v <= hi;
}

void check_states(const ChartStatesOptions& s, Out& out) {
    const auto one = [&](const ChartStateStyle& st, const char* at) {
        if (!unit(st.value)) {
            out.error("TESSERA_CHART_STATES", std::string("options.states.") + at + ".value",
                      "a state filter value is between 0 and 1");
        }
        if (!unit(st.dim_others)) {
            out.error("TESSERA_CHART_STATES", std::string("options.states.") + at + ".dim_others",
                      "dim_others is an opacity factor between 0 and 1");
        }
    };
    one(s.hover, "hover");
    one(s.active, "active");
}

void check_label(const ChartAnnotationLabel& label, const std::string& at, Out& out) {
    if (!in_range(label.font_size, 6.0f, 72.0f)) {
        out.error("TESSERA_CHART_ANNOTATION", at + ".label.font_size",
                  "a label font size is between 6 and 72 pixels");
    }
}

void check_line(const ChartLineAnnotation& a, const std::string& at, Out& out) {
    if (!std::isfinite(a.at) && a.category.empty()) {
        out.error("TESSERA_CHART_ANNOTATION", at + ".at", "a line position must be finite");
    }
    if (!in_range(a.width, 0.0f, 32.0f)) {
        out.error("TESSERA_CHART_ANNOTATION", at + ".width",
                  "a line width is between 0 and 32 pixels");
    }
    if (std::ranges::any_of(a.dash_array,
                            [](float v) { return !(std::isfinite(v) && v >= 0.0f); })) {
        out.error("TESSERA_CHART_ANNOTATION", at + ".dash_array",
                  "a dash entry is a length in pixels, finite and not negative");
    }
    check_label(a.label, at, out);
}

void check_band(const ChartBandAnnotation& a, const std::string& at, Out& out) {
    if (!std::isfinite(a.from) || !std::isfinite(a.to)) {
        out.error("TESSERA_CHART_ANNOTATION", at, "a band needs finite from and to");
    }
    if (!unit(a.opacity)) {
        out.error("TESSERA_CHART_ANNOTATION", at + ".opacity", "opacity is between 0 and 1");
    }
    check_label(a.label, at, out);
}

template<typename T> void check_count(const std::vector<T>& list, const char* name, Out& out) {
    if (list.size() > kMaxChartAnnotationsPerKind) {
        out.warning("TESSERA_CHART_ANNOTATION_COUNT", std::string("options.annotations.") + name,
                    std::format("at most {} are drawn", kMaxChartAnnotationsPerKind));
    }
}

void check_annotations(const ChartAnnotations& a, Out& out) {
    check_count(a.y_lines, "y_lines", out);
    check_count(a.x_lines, "x_lines", out);
    check_count(a.y_bands, "y_bands", out);
    check_count(a.x_bands, "x_bands", out);
    check_count(a.points, "points", out);
    check_count(a.texts, "texts", out);
    check_count(a.images, "images", out);
    for (std::size_t i = 0; i < a.y_lines.size(); ++i) {
        check_line(a.y_lines[i], std::format("options.annotations.y_lines[{}]", i), out);
    }
    for (std::size_t i = 0; i < a.x_lines.size(); ++i) {
        check_line(a.x_lines[i], std::format("options.annotations.x_lines[{}]", i), out);
    }
    for (std::size_t i = 0; i < a.y_bands.size(); ++i) {
        check_band(a.y_bands[i], std::format("options.annotations.y_bands[{}]", i), out);
    }
    for (std::size_t i = 0; i < a.x_bands.size(); ++i) {
        check_band(a.x_bands[i], std::format("options.annotations.x_bands[{}]", i), out);
    }
    for (std::size_t i = 0; i < a.points.size(); ++i) {
        const ChartPointAnnotation& p = a.points[i];
        const std::string at = std::format("options.annotations.points[{}]", i);
        if ((!std::isfinite(p.x) && p.category.empty()) || !std::isfinite(p.y)) {
            out.error("TESSERA_CHART_ANNOTATION", at,
                      "a point needs a finite x (or category) and y");
        }
        if (!in_range(p.size, 0.0f, 64.0f)) {
            out.error("TESSERA_CHART_ANNOTATION", at + ".size",
                      "a point size is between 0 and 64 pixels");
        }
        check_label(p.label, at, out);
    }
    for (std::size_t i = 0; i < a.texts.size(); ++i) {
        const ChartTextAnnotation& t = a.texts[i];
        const std::string at = std::format("options.annotations.texts[{}]", i);
        if (!std::isfinite(t.x) || !std::isfinite(t.y)) {
            out.error("TESSERA_CHART_ANNOTATION", at, "a text position must be finite");
        }
        if (!in_range(t.font_size, 6.0f, 72.0f)) {
            out.error("TESSERA_CHART_ANNOTATION", at + ".font_size",
                      "a font size is between 6 and 72 pixels");
        }
    }
    for (std::size_t i = 0; i < a.images.size(); ++i) {
        const ChartImageAnnotation& m = a.images[i];
        const std::string at = std::format("options.annotations.images[{}]", i);
        const ChartAnnotationBitmap* b = m.bitmap.get();
        const bool sized = b != nullptr && b->width > 0 && b->height > 0 &&
                           b->width <= kMaxChartAnnotationImageSide &&
                           b->height <= kMaxChartAnnotationImageSide &&
                           b->rgba.size() == static_cast<std::size_t>(b->width) * b->height * 4U;
        if (!sized) {
            out.error("TESSERA_CHART_ANNOTATION", at + ".bitmap",
                      std::format("an image needs RGBA8 pixels of width * height * 4 bytes, each "
                                  "side 1..{}",
                                  kMaxChartAnnotationImageSide));
        }
        if (!std::isfinite(m.x) || !std::isfinite(m.y) || !in_range(m.width, 1.0f, 8192.0f) ||
            !in_range(m.height, 1.0f, 8192.0f)) {
            out.error("TESSERA_CHART_ANNOTATION", at,
                      "an image needs a finite position and a size of 1..8192 pixels");
        }
    }
}

void check_empty_states(const ChartOptions& o, Out& out) {
    if (!in_range(o.no_data.font_size, 6.0f, 72.0f)) {
        out.error("TESSERA_CHART_EMPTY_STATE", "options.no_data.font_size",
                  "a font size is between 6 and 72 pixels");
    }
    if (!in_range(o.loading.font_size, 6.0f, 72.0f)) {
        out.error("TESSERA_CHART_EMPTY_STATE", "options.loading.font_size",
                  "a font size is between 6 and 72 pixels");
    }
    if (!(std::isfinite(o.loading.period_ms) && o.loading.period_ms >= 200.0 &&
          o.loading.period_ms <= 10000.0)) {
        out.error("TESSERA_CHART_EMPTY_STATE", "options.loading.period_ms",
                  "the loading pulse period is between 200 and 10000 ms");
    }
}

void check_responsive(const std::vector<ChartResponsiveRule>& rules, Out& out) {
    for (std::size_t i = 0; i < rules.size(); ++i) {
        const ChartResponsiveRule& r = rules[i];
        const std::string at = std::format("options.responsive[{}]", i);
        if (!std::isfinite(r.max_width) || r.max_width < 0.0f) {
            out.error("TESSERA_CHART_RESPONSIVE", at + ".max_width",
                      "max_width is a width in pixels, finite and not negative");
        }
        const ChartResponsiveOverride& a = r.apply;
        const auto bad_int = [](const std::optional<int>& v) {
            return v.has_value() && (*v < 2 || *v > 20);
        };
        const auto bad_f = [](const std::optional<float>& v, float lo, float hi) {
            return v.has_value() && !in_range(*v, lo, hi);
        };
        if (bad_int(a.x_tick_amount) || bad_int(a.y_tick_amount)) {
            out.error("TESSERA_CHART_RESPONSIVE", at, "a tick amount is between 2 and 20");
        }
        if (bad_f(a.font_scale, 0.5f, 2.0f) || bad_f(a.marker_size, 0.0f, 64.0f) ||
            bad_f(a.stroke_width, 0.0f, 32.0f) || bad_f(a.column_width, 1.0f, 100.0f)) {
            out.error("TESSERA_CHART_RESPONSIVE", at,
                      "an override is outside its range (font_scale 0.5..2, marker_size 0..64, "
                      "stroke_width 0..32, column_width 1..100)");
        }
    }
}

} // namespace

void check_extra_options(const ChartSpec& spec, std::vector<ChartDiagnostic>& list) {
    Out out{list};
    const ChartOptions& o = spec.options;
    check_states(o.states, out);
    check_annotations(o.annotations, out);
    check_empty_states(o, out);
    check_responsive(o.responsive, out);
    if (o.animations.spring &&
        !(std::isfinite(o.animations.spring_damping) && o.animations.spring_damping >= 0.1f &&
          o.animations.spring_damping <= 1.0f)) {
        out.error("TESSERA_CHART_ANIMATION", "options.animations.spring_damping",
                  "the spring damping ratio is between 0.1 and 1");
    }
    if (o.no_data.enabled || o.loading.enabled) {
        // The chart draws its empty state: no data is not an error.
        for (ChartDiagnostic& d : list) {
            if (d.code == "TESSERA_CHART_NO_SERIES" || d.code == "TESSERA_CHART_SERIES_DATA") {
                d.severity = ChartDiagnosticSeverity::Warning;
            }
        }
    }
}

} // namespace tessera::ui::chart::detail

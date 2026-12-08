// SPDX-License-Identifier: MIT
//
// Validation of the polar options and series (chart_polar.hpp, validate_polar_options).

#include "chart_polar_internal.hpp"

#include <format>
#include <limits>
#include <optional>
#include <utility>

namespace tessera::ui::chart {

namespace {

class Out {
public:
    explicit Out(std::vector<ChartDiagnostic>& v)
        : v_(v) {}
    void error(const char* code, std::string path, std::string message) {
        v_.push_back({ChartDiagnosticSeverity::Error, code, std::move(path), std::move(message)});
    }
    void warning(const char* code, std::string path, std::string message) {
        v_.push_back({ChartDiagnosticSeverity::Warning, code, std::move(path), std::move(message)});
    }

private:
    std::vector<ChartDiagnostic>& v_;
};

bool in_range(float v, float lo, float hi) noexcept {
    return std::isfinite(v) && v >= lo && v <= hi;
}

bool single_series(ChartType t) noexcept {
    return t != ChartType::Radar;
}

} // namespace

bool polar_draws_fill(ChartType type, ChartFillType fill) noexcept {
    if (!is_polar_type(type)) {
        return false;
    }
    return !(type == ChartType::Radar && fill == ChartFillType::Pattern);
}

void validate_polar_options(const ChartSpec& spec, std::vector<ChartDiagnostic>& diagnostics) {
    if (!is_polar_type(spec.type)) {
        return;
    }
    Out out(diagnostics);
    const ChartPolarOptions& p = spec.options.polar;
    const ChartType t = spec.type;
    const bool dial = t == ChartType::RadialBar || t == ChartType::Gauge;

    for (const auto& [name, v] :
         {std::pair<const char*, const std::optional<float>*>{"start_angle", &p.start_angle},
          {"end_angle", &p.end_angle}}) {
        if (v->has_value() && !in_range(**v, -360.0f, 360.0f)) {
            out.error("TESSERA_CHART_POLAR_ANGLE", std::string("options.polar.") + name,
                      "an angle is degrees between -360 and 360");
        }
    }
    if (dial) {
        const float start = p.start_angle.value_or(t == ChartType::Gauge ? -120.0f : 0.0f);
        const float end = p.end_angle.value_or(t == ChartType::Gauge ? 120.0f : 360.0f);
        const float sweep = end - start;
        if (std::isfinite(sweep) && !(sweep > 0.0f && sweep <= 360.0f)) {
            out.error("TESSERA_CHART_POLAR_ANGLE", "options.polar.end_angle",
                      "end_angle must be above start_angle by at most 360 degrees");
        }
    } else if (p.end_angle.has_value()) {
        out.warning("TESSERA_CHART_POLAR_IGNORED", "options.polar.end_angle",
                    std::format("a {} chart ignores end_angle", chart_type_name(t)));
    }
    if (t == ChartType::Funnel || t == ChartType::Pyramid) {
        if (p.start_angle.has_value()) {
            out.warning("TESSERA_CHART_POLAR_IGNORED", "options.polar.start_angle",
                        std::format("a {} chart ignores start_angle", chart_type_name(t)));
        }
    }

    if (!in_range(p.hollow_ratio, 0.0f, 0.9f) || !in_range(p.ring_gap, 0.0f, 0.9f)) {
        out.error("TESSERA_CHART_POLAR_RATIO", "options.polar.hollow_ratio",
                  "hollow_ratio and ring_gap are shares between 0 and 0.9");
    }
    if (!in_range(p.gauge_thickness, 0.02f, 0.6f)) {
        out.error("TESSERA_CHART_POLAR_RATIO", "options.polar.gauge_thickness",
                  "gauge_thickness is a share of the radius between 0.02 and 0.6");
    }
    if (!in_range(p.neck_ratio, 0.0f, 1.0f)) {
        out.error("TESSERA_CHART_POLAR_RATIO", "options.polar.neck_ratio",
                  "neck_ratio is a share between 0 and 1");
    }
    if (!in_range(p.track_opacity, 0.0f, 1.0f)) {
        out.error("TESSERA_CHART_POLAR_RATIO", "options.polar.track_opacity",
                  "track_opacity is between 0 and 1");
    }
    if (p.rings < 1 || p.rings > 12) {
        out.error("TESSERA_CHART_POLAR_RINGS", "options.polar.rings", "rings is 1 to 12");
    }
    if (!in_range(p.segment_gap, 0.0f, 64.0f)) {
        out.error("TESSERA_CHART_POLAR_RINGS", "options.polar.segment_gap",
                  "segment_gap is 0 to 64 pixels");
    }

    const bool bad_min = p.min.has_value() && !std::isfinite(*p.min);
    const bool bad_max = p.max.has_value() && !std::isfinite(*p.max);
    if (bad_min || bad_max || (p.min && p.max && !(*p.min < *p.max))) {
        out.error("TESSERA_CHART_POLAR_DOMAIN", "options.polar.min",
                  "min and max are finite and min is below max");
    }
    double previous = -std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < p.thresholds.size(); ++i) {
        const double u = p.thresholds[i].upto;
        if (!std::isfinite(u) || !(u > previous)) {
            out.error("TESSERA_CHART_POLAR_DOMAIN", std::format("options.polar.thresholds[{}]", i),
                      "thresholds are finite and ascending");
            break;
        }
        previous = u;
    }
    if (!p.thresholds.empty() && t != ChartType::Gauge) {
        out.warning("TESSERA_CHART_POLAR_IGNORED", "options.polar.thresholds",
                    std::format("a {} chart ignores thresholds", chart_type_name(t)));
    }

    if (single_series(t) && spec.series.size() > 1) {
        out.warning("TESSERA_CHART_POLAR_IGNORED", "series[1]",
                    std::format("a {} chart reads only the first series", chart_type_name(t)));
    }
    if (!spec.series.empty()) {
        const std::vector<double>& first = spec.series.front().data;
        if (t == ChartType::Radar) {
            std::size_t spokes = spec.options.xaxis.categories.size();
            for (const ChartSeriesSpec& s : spec.series) {
                spokes = std::max(spokes, s.data.size());
            }
            if (spokes < 3) {
                out.error("TESSERA_CHART_POLAR_SPOKES", "series",
                          "a radar chart needs at least 3 categories or data points");
            }
            if (spokes > kMaxPolarItems) {
                out.warning("TESSERA_CHART_POLAR_ITEMS", "series",
                            std::format("only the first {} spokes are drawn", kMaxPolarItems));
            }
        } else if (t != ChartType::Gauge && first.size() > kMaxPolarItems) {
            out.warning("TESSERA_CHART_POLAR_ITEMS", "series[0].data",
                        std::format("only the first {} items are drawn", kMaxPolarItems));
        }
        const bool sizes =
            t == ChartType::PolarArea || t == ChartType::Funnel || t == ChartType::Pyramid;
        if (sizes && std::ranges::any_of(first, [](double v) { return v < 0.0; })) {
            out.warning(
                "TESSERA_CHART_POLAR_NEGATIVE", "series[0].data",
                std::format("a negative value counts as zero in a {} chart", chart_type_name(t)));
        }
    }
    if (spec.options.fill.type != ChartFillType::Solid &&
        !polar_draws_fill(t, spec.options.fill.type)) {
        out.warning("TESSERA_CHART_POLAR_IGNORED", "options.fill.type",
                    "a radar polygon is not convex: a pattern fill is drawn solid");
    }
}

} // namespace tessera::ui::chart

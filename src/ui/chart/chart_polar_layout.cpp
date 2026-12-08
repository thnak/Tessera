// SPDX-License-Identifier: MIT
//
// Polar chart layout: radialBar, gauge, polarArea and radar. See chart_polar.hpp and
// docs/design/chart-polar.md.

#include "chart_polar_internal.hpp"
#include "tessera/ui/chart/chart_scale.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <limits>

namespace tessera::ui::chart {

using rendering::path::PointF;
using rendering::rhi::Rect;

bool is_polar_type(ChartType type) noexcept {
    return type == ChartType::RadialBar || type == ChartType::Gauge ||
           type == ChartType::PolarArea || type == ChartType::Radar || type == ChartType::Funnel ||
           type == ChartType::Pyramid;
}

bool polar_colors_by_point(ChartType type) noexcept {
    return type == ChartType::RadialBar || type == ChartType::PolarArea ||
           type == ChartType::Funnel || type == ChartType::Pyramid;
}

std::size_t polar_item_count(const ChartSpec& spec) noexcept {
    if (spec.type == ChartType::Gauge) {
        return 1;
    }
    if (spec.type == ChartType::Radar) {
        return spec.series.size();
    }
    if (!polar_colors_by_point(spec.type) || spec.series.empty()) {
        return 0;
    }
    return std::min(spec.series.front().data.size(), kMaxPolarItems);
}

namespace detail {

PolarValues polar_point_values(const ChartSpec& spec, bool clamp_negative) {
    PolarValues out;
    if (spec.series.empty()) {
        return out;
    }
    const std::vector<double>& data = spec.series.front().data;
    const std::size_t n = std::min(data.size(), kMaxPolarItems);
    out.size.reserve(n);
    out.raw.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double v = std::isfinite(data[i]) ? data[i] : 0.0;
        out.raw.push_back(v);
        out.size.push_back(clamp_negative ? std::max(v, 0.0) : v);
    }
    return out;
}

} // namespace detail

namespace {

using detail::kPolarDegToRad;
using detail::kPolarTop;
using detail::polar_is_hidden;
using detail::polar_point;

float fraction_of(double v, double lo, double hi) noexcept {
    if (!(hi > lo)) {
        return 0.0f;
    }
    return static_cast<float>(std::clamp((v - lo) / (hi - lo), 0.0, 1.0));
}

// The dial of radialBar (full circle) and gauge (a 240 degree dial) in screen angles.
void dial(PolarLayout& l, const ChartOptions& o, float default_start, float default_end) {
    const float dir = o.polar.rtl ? -1.0f : 1.0f; // a mirrored dial runs counter-clockwise
    const float s = o.polar.start_angle.value_or(default_start);
    const float e = o.polar.end_angle.value_or(default_end);
    l.start_angle = dir * s * kPolarDegToRad + kPolarTop;
    l.end_angle = dir * e * kPolarDegToRad + kPolarTop;
}

ChartSector sector_of(const PolarLayout& l, float r_in, float r_out, float a0, float a1) {
    return ChartSector{l.center, r_in, r_out, a0, a1};
}

void layout_radial_bar(PolarLayout& l, const ChartSpec& spec, const PolarLayoutParams& p) {
    const ChartOptions& o = spec.options;
    const detail::PolarValues values = detail::polar_point_values(spec, false);
    const std::size_t n = values.size.size();
    if (n == 0) {
        return;
    }
    dial(l, o, 0.0f, 360.0f);
    l.domain_min = o.polar.min.value_or(0.0);
    l.domain_max = o.polar.max.value_or(100.0);
    l.outer_radius = std::max(0.5f * std::min(p.plot.width, p.plot.height) - 2.0f * p.scale, 1.0f);
    l.inner_radius = l.outer_radius * o.polar.hollow_ratio;
    const float pitch = (l.outer_radius - l.inner_radius) / static_cast<float>(n);
    const float thick = std::max(pitch * (1.0f - o.polar.ring_gap), 1.0f);
    const float span = l.end_angle - l.start_angle;
    for (std::size_t i = 0; i < n; ++i) {
        PolarMark m;
        m.kind = PolarMarkKind::Ring;
        m.index = i;
        m.hidden = polar_is_hidden(p.hidden, i);
        m.r_out = l.outer_radius - static_cast<float>(i) * pitch;
        m.r_in = std::max(m.r_out - thick, 0.0f);
        m.value = values.raw[i];
        m.fraction = m.hidden ? 0.0f : fraction_of(m.value, l.domain_min, l.domain_max);
        m.a0 = l.start_angle;
        m.a1 = l.start_angle + m.fraction * span;
        m.anchor = polar_point(l.center, 0.5f * (m.r_in + m.r_out), m.a1);
        l.visible_items += m.hidden ? 0 : 1;
        if (o.polar.track_opacity > 0.0f) {
            l.tracks.push_back(
                {sector_of(l, m.r_in, m.r_out, l.start_angle, l.end_angle), false, {}});
        }
        l.marks.push_back(m);
    }
}

void layout_gauge(PolarLayout& l, const ChartSpec& spec, const PolarLayoutParams& p) {
    const ChartOptions& o = spec.options;
    if (spec.series.empty() || spec.series.front().data.empty()) {
        return;
    }
    dial(l, o, -120.0f, 120.0f);
    l.domain_min = o.polar.min.value_or(0.0);
    l.domain_max = o.polar.max.value_or(100.0);
    const double raw = spec.series.front().data.front();
    const double value = std::isfinite(raw) ? raw : l.domain_min;
    const float thickness = o.polar.gauge_thickness;
    const detail::PolarUnitBox box =
        detail::polar_arc_box(l.start_angle, l.end_angle, 1.0f - thickness);
    const float bw = std::max(box.x1 - box.x0, 1e-3f);
    const float bh = std::max(box.y1 - box.y0, 1e-3f);
    // The range labels live under the arc ends: pad_y is kept free at the bottom.
    const float avail_w = std::max(p.plot.width - 4.0f * p.scale, 1.0f);
    const float avail_h = std::max(p.plot.height - p.pad_y - 4.0f * p.scale, 1.0f);
    l.outer_radius = std::max(std::min(avail_w / bw, avail_h / bh), 1.0f);
    l.inner_radius = l.outer_radius * (1.0f - thickness);
    const float cx = p.plot.x + 0.5f * p.plot.width - l.outer_radius * 0.5f * (box.x0 + box.x1);
    const float cy =
        p.plot.y + 0.5f * (p.plot.height - p.pad_y) - l.outer_radius * 0.5f * (box.y0 + box.y1);
    l.center = {cx, cy};
    const float span = l.end_angle - l.start_angle;

    PolarMark m;
    m.kind = PolarMarkKind::Arc;
    m.hidden = polar_is_hidden(p.hidden, 0);
    m.r_in = l.inner_radius;
    m.r_out = l.outer_radius;
    m.value = value;
    m.fraction = m.hidden ? 0.0f : fraction_of(value, l.domain_min, l.domain_max);
    m.a0 = l.start_angle;
    m.a1 = l.start_angle + m.fraction * span;
    m.anchor = polar_point(l.center, 0.5f * (m.r_in + m.r_out), m.a1);
    // Threshold zones tint the track; the value arc takes the colour of the zone it is in.
    double previous = l.domain_min;
    for (const ChartThresholdZone& zone : o.polar.thresholds) {
        const float f0 = fraction_of(previous, l.domain_min, l.domain_max);
        const float f1 = fraction_of(zone.upto, l.domain_min, l.domain_max);
        PolarTrack t;
        t.sector = sector_of(l, l.inner_radius, l.outer_radius, l.start_angle + f0 * span,
                             l.start_angle + f1 * span);
        t.zone = true;
        t.color = zone.color;
        l.tracks.push_back(t);
        if (!m.has_color && value <= zone.upto) {
            m.has_color = true;
            m.color = zone.color;
        }
        previous = zone.upto;
    }
    if (!m.has_color && !o.polar.thresholds.empty()) {
        m.has_color = true;
        m.color = o.polar.thresholds.back().color;
    }
    if (o.polar.thresholds.empty() && o.polar.track_opacity > 0.0f) {
        l.tracks.push_back(
            {sector_of(l, l.inner_radius, l.outer_radius, l.start_angle, l.end_angle), false, {}});
    }
    l.visible_items = m.hidden ? 0 : 1;
    l.marks.push_back(m);
}

void layout_polar_area(PolarLayout& l, const ChartSpec& spec, const PolarLayoutParams& p) {
    const ChartOptions& o = spec.options;
    const detail::PolarValues values = detail::polar_point_values(spec, true);
    const std::size_t n = values.size.size();
    if (n == 0) {
        return;
    }
    const float dir = o.polar.rtl ? -1.0f : 1.0f;
    l.start_angle = dir * o.polar.start_angle.value_or(0.0f) * kPolarDegToRad + kPolarTop;
    double top = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        if (!polar_is_hidden(p.hidden, i)) {
            top = std::max(top, values.size[i]);
        }
    }
    const ChartNiceScale scale = chart_nice_scale(0.0, top > 0.0 ? top : 1.0, 6, true);
    l.domain_min = 0.0;
    l.domain_max = o.polar.max.value_or(scale.max);
    l.outer_radius = std::max(0.5f * std::min(p.plot.width, p.plot.height) - 2.0f * p.scale, 1.0f);
    for (int t = 1; t < scale.count; ++t) {
        const double v = scale.tick(t);
        if (v > l.domain_min && v <= l.domain_max) {
            l.grid_values.push_back(v);
            l.grid_radii.push_back(l.outer_radius * fraction_of(v, 0.0, l.domain_max));
        }
    }
    const float step = dir * kPolarTwoPi / static_cast<float>(n);
    for (std::size_t i = 0; i < n; ++i) {
        PolarMark m;
        m.kind = PolarMarkKind::Wedge;
        m.index = i;
        m.hidden = polar_is_hidden(p.hidden, i);
        m.a0 = l.start_angle + static_cast<float>(i) * step;
        m.a1 = m.a0 + step;
        m.value = values.raw[i];
        m.fraction = m.hidden ? 0.0f : fraction_of(values.size[i], 0.0, l.domain_max);
        m.r_out = l.outer_radius * m.fraction;
        m.anchor = polar_point(l.center, 0.65f * m.r_out, 0.5f * (m.a0 + m.a1));
        l.visible_items += m.hidden ? 0 : 1;
        l.marks.push_back(m);
    }
}

void layout_radar(PolarLayout& l, const ChartSpec& spec, const PolarLayoutParams& p) {
    const ChartOptions& o = spec.options;
    std::size_t spokes = o.xaxis.categories.size();
    double lo = 0.0;
    double hi = 0.0;
    for (const ChartSeriesSpec& s : spec.series) {
        spokes = std::max(spokes, s.data.size());
        for (const double v : s.data) {
            if (std::isfinite(v)) {
                lo = std::min(lo, v);
                hi = std::max(hi, v);
            }
        }
    }
    spokes = std::min(spokes, kMaxPolarItems);
    if (spokes < 3 || spec.series.empty()) {
        return;
    }
    l.spokes = spokes;
    l.series_count = spec.series.size();
    const float dir = o.polar.rtl ? -1.0f : 1.0f;
    l.start_angle = dir * o.polar.start_angle.value_or(0.0f) * kPolarDegToRad + kPolarTop;
    const int target = std::clamp(o.polar.rings, 1, 12) + 1;
    const ChartNiceScale scale = chart_nice_scale(
        o.yaxis.min.value_or(lo), o.yaxis.max.value_or(hi > lo ? hi : lo + 1.0), target, false);
    l.domain_min = o.yaxis.min.value_or(scale.min);
    l.domain_max = o.yaxis.max.value_or(scale.max);
    if (!(l.domain_max > l.domain_min)) {
        l.domain_max = l.domain_min + 1.0;
    }
    l.outer_radius =
        std::max(std::min(0.5f * p.plot.width - p.pad_x, 0.5f * p.plot.height - p.pad_y), 1.0f);
    if (o.yaxis.min.has_value() || o.yaxis.max.has_value()) {
        const int rings = std::clamp(o.polar.rings, 1, 12);
        for (int i = 1; i <= rings; ++i) {
            const double v = l.domain_min + (l.domain_max - l.domain_min) * i / rings;
            l.grid_values.push_back(v);
            l.grid_radii.push_back(l.outer_radius * static_cast<float>(i) /
                                   static_cast<float>(rings));
        }
    } else {
        for (int t = 0; t < scale.count; ++t) {
            const double v = scale.tick(t);
            if (v > l.domain_min && v <= l.domain_max) {
                l.grid_values.push_back(v);
                l.grid_radii.push_back(l.outer_radius * fraction_of(v, l.domain_min, l.domain_max));
            }
        }
    }
    const float step = dir * kPolarTwoPi / static_cast<float>(spokes);
    for (std::size_t k = 0; k < spokes; ++k) {
        l.spoke_angles.push_back(l.start_angle + static_cast<float>(k) * step);
    }
    for (std::size_t s = 0; s < spec.series.size(); ++s) {
        const bool hidden = polar_is_hidden(p.hidden, s);
        l.visible_items += hidden ? 0 : 1;
        for (std::size_t k = 0; k < spokes; ++k) {
            PolarMark m;
            m.kind = PolarMarkKind::Vertex;
            m.series = s;
            m.index = k;
            m.hidden = hidden;
            m.a0 = m.a1 = l.spoke_angles[k];
            const double v = k < spec.series[s].data.size()
                                 ? spec.series[s].data[k]
                                 : std::numeric_limits<double>::quiet_NaN();
            m.value = std::isfinite(v) ? v : l.domain_min;
            m.fraction = hidden ? 0.0f : fraction_of(m.value, l.domain_min, l.domain_max);
            m.r_out = l.outer_radius * m.fraction;
            m.anchor = polar_point(l.center, m.r_out, m.a0);
            l.marks.push_back(m);
        }
    }
}

} // namespace

PolarLayout layout_polar(const ChartSpec& spec, const PolarLayoutParams& params) {
    PolarLayout l;
    l.type = spec.type;
    l.plot = params.plot;
    if (!is_polar_type(spec.type) || !(params.plot.width > 2.0f) || !(params.plot.height > 2.0f)) {
        return l;
    }
    l.center = {params.plot.x + 0.5f * params.plot.width,
                params.plot.y + 0.5f * params.plot.height};
    switch (spec.type) {
    case ChartType::RadialBar:
        layout_radial_bar(l, spec, params);
        break;
    case ChartType::Gauge:
        layout_gauge(l, spec, params);
        break;
    case ChartType::PolarArea:
        layout_polar_area(l, spec, params);
        break;
    case ChartType::Radar:
        layout_radar(l, spec, params);
        break;
    case ChartType::Funnel:
    case ChartType::Pyramid:
        detail::layout_polar_stack(l, spec, params);
        break;
    default:
        break;
    }
    return l;
}

} // namespace tessera::ui::chart

// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_responsive.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {
namespace {

void scale_font(float& px, float k) noexcept {
    px = std::clamp(px * k, 6.0f, 72.0f);
}

void apply_override(ChartOptions& o, const ChartResponsiveOverride& a) {
    if (a.legend_show) {
        o.legend.show = *a.legend_show;
    }
    if (a.legend_position) {
        o.legend.position = *a.legend_position;
    }
    if (a.data_labels_enabled) {
        o.data_labels.enabled = *a.data_labels_enabled;
    }
    if (a.title_show && !*a.title_show) {
        o.title.text.clear();
        o.subtitle.text.clear();
    }
    if (a.x_labels_show) {
        o.xaxis.labels.show = *a.x_labels_show;
    }
    if (a.y_labels_show) {
        o.yaxis.labels.show = *a.y_labels_show;
    }
    if (a.x_title_show && !*a.x_title_show) {
        o.xaxis.title.text.clear();
        o.yaxis.title.text.clear();
    }
    if (a.x_tick_amount) {
        o.xaxis.tick_amount = *a.x_tick_amount;
    }
    if (a.y_tick_amount) {
        o.yaxis.tick_amount = *a.y_tick_amount;
    }
    if (a.marker_size) {
        o.markers.size = *a.marker_size;
    }
    if (a.stroke_width) {
        o.stroke.width = *a.stroke_width;
    }
    if (a.column_width) {
        o.bar.column_width = *a.column_width;
    }
    if (a.grid_show) {
        o.grid.show = *a.grid_show;
    }
    if (a.font_scale) {
        const float k = *a.font_scale;
        scale_font(o.title.font_size, k);
        scale_font(o.subtitle.font_size, k);
        scale_font(o.legend.font_size, k);
        scale_font(o.data_labels.font_size, k);
        scale_font(o.xaxis.labels.font_size, k);
        scale_font(o.yaxis.labels.font_size, k);
        scale_font(o.xaxis.title.font_size, k);
        scale_font(o.yaxis.title.font_size, k);
        for (ChartLineAnnotation& l : o.annotations.y_lines) {
            scale_font(l.label.font_size, k);
        }
        for (ChartLineAnnotation& l : o.annotations.x_lines) {
            scale_font(l.label.font_size, k);
        }
        for (ChartBandAnnotation& b : o.annotations.y_bands) {
            scale_font(b.label.font_size, k);
        }
        for (ChartBandAnnotation& b : o.annotations.x_bands) {
            scale_font(b.label.font_size, k);
        }
        for (ChartPointAnnotation& p : o.annotations.points) {
            scale_font(p.label.font_size, k);
        }
        for (ChartTextAnnotation& t : o.annotations.texts) {
            scale_font(t.font_size, k);
        }
    }
}

} // namespace

bool chart_responsive_matches(const ChartResponsiveRule& rule, double logical_width) noexcept {
    const bool measured = std::isfinite(logical_width) && logical_width >= 0.0;
    if (rule.max_width > 0.0f && measured && logical_width <= static_cast<double>(rule.max_width)) {
        return true;
    }
    return rule.size_class.has_value() &&
           responsive::size_class_for(logical_width) == *rule.size_class;
}

ChartSpec resolve_chart_responsive(const ChartSpec& spec, double logical_width) {
    ChartSpec out = spec;
    for (const ChartResponsiveRule& rule : spec.options.responsive) {
        if (chart_responsive_matches(rule, logical_width)) {
            apply_override(out.options, rule.apply);
        }
    }
    // Resolved once: a resolved spec carries no rules, so resolving it again changes nothing (a
    // font scale must not apply twice).
    out.options.responsive.clear();
    return out;
}

} // namespace tessera::ui::chart

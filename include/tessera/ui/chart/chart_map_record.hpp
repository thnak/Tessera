// SPDX-License-Identifier: MIT
//
// The bridge from the typed `options`, `series` and `type` props of `Chart.tsx` to a `MapSpec`
// (ADR-103 records, docs/design/chart-map-family.md section 10), the map sibling of
// `chart_spec_from_records`. The generated aggregates are read by member name, so this header names
// no generated type; a member the TSX type lacks is a compile error at the call. The mapping is
// total and never throws: an omitted member keeps the C++ default of `MapOptions`, and a name or
// colour that does not parse is a `TESSERA_CHART_RECORD_VALUE` diagnostic (Error for the chart
// `type`, Warning for the rest, the member keeps its default).
//
// Shared option groups are read from the common records: `title`, `theme.mode`, `legend.show`,
// `tooltip.enabled`, `dataLabels.enabled`, `animations` and `colors`; the map's own are in `geo`.

#pragma once

#include "tessera/ui/chart/chart_map.hpp"
#include "tessera/ui/chart/chart_record.hpp"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::chart {

struct MapRecordResult {
    MapSpec spec;
    std::vector<ChartDiagnostic> diagnostics;
};

// True for the `type` names this header maps: "choropleth", "bubbleMap", "arcs", "routes".
[[nodiscard]] inline bool is_map_type_name(std::string_view type) noexcept {
    return map_kind_from_name(type).has_value();
}

template<class Options, class SeriesList>
[[nodiscard]] MapRecordResult map_spec_from_records(std::string_view type, const Options& options,
                                                    const SeriesList& series) {
    using namespace record_detail;
    MapRecordResult result;
    Sink sink(result.diagnostics);
    MapSpec& spec = result.spec;
    MapOptions& out = spec.options;
    if (const auto kind = map_kind_from_name(type)) {
        spec.kind = *kind;
    } else {
        sink.bad_name("type", "map type", type, ChartDiagnosticSeverity::Error);
    }

    for (const auto& item : series) {
        if (item.regions.has_value()) {
            for (const auto& d : *item.regions) {
                spec.data.push_back(MapDatum{d.key, static_cast<double>(d.value)});
            }
        }
        if (item.flows.has_value()) {
            for (const auto& f : *item.flows) {
                MapFlow flow;
                flow.from = f.from;
                flow.to = f.to;
                set(f.value, flow.value);
                if (f.name.has_value()) {
                    flow.name = *f.name;
                }
                set(f.straight, flow.straight);
                if (f.via.has_value()) {
                    for (const auto& p : *f.via) {
                        flow.via.push_back(MapLonLat{p.lon, p.lat});
                    }
                }
                spec.flows.push_back(std::move(flow));
            }
        }
    }

    if (options.title.has_value()) {
        out.title = options.title->text;
    }
    if (options.theme.has_value()) {
        ChartThemeMode mode = ChartThemeMode::Light;
        set_named(options.theme->mode, mode, chart_theme_mode_from_name, sink, "options.theme.mode",
                  "theme mode");
        out.dark = mode == ChartThemeMode::Dark;
    }
    if (options.legend.has_value()) {
        set(options.legend->show, out.legend);
    }
    if (options.tooltip.has_value()) {
        set(options.tooltip->enabled, out.tooltip);
    }
    if (options.dataLabels.has_value()) {
        set(options.dataLabels->enabled, out.data_labels);
    }
    if (options.animations.has_value()) {
        const auto& in = *options.animations;
        out.animations.enabled = true; // naming the group turns the animation on
        set(in.enabled, out.animations.enabled);
        set(in.speed, out.animations.speed_ms);
        set(in.delay, out.animations.delay_ms);
        set(in.gradually, out.animations.gradually);
        set(in.dynamic, out.animations.dynamic);
    }
    if (options.colors.has_value()) {
        for (const std::string& text : *options.colors) {
            if (const auto color = chart_color_from_text(text)) {
                out.colors.push_back(*color);
            } else {
                sink.bad_name("options.colors", "colour", text);
            }
        }
    }
    if (!options.geo.has_value()) {
        return result;
    }
    const auto& geo = *options.geo;
    if (geo.geometry.has_value()) {
        spec.geometry = *geo.geometry;
    }
    if (geo.label.has_value()) {
        spec.root_label = *geo.label;
    }
    if (geo.projection.has_value()) {
        if (const auto kind = map_projection_from_name(*geo.projection)) {
            out.projection.kind = *kind;
        } else {
            sink.bad_name("options.geo.projection", "projection", *geo.projection);
        }
    }
    set(geo.centerLon, out.projection.center_lon);
    set(geo.centerLat, out.projection.center_lat);
    if (geo.layout.has_value()) {
        if (const auto layout = map_layout_from_name(*geo.layout)) {
            out.layout = *layout;
        } else {
            sink.bad_name("options.geo.layout", "layout", *geo.layout);
        }
    }
    if (geo.tileLayout.has_value()) {
        out.tile_layout = *geo.tileLayout;
    }
    set(geo.fuzzyJoin, out.fuzzy_join);
    set(geo.drilldown, out.drilldown);
    set(geo.zoom, out.zoom);
    set(geo.maxZoom, out.max_zoom);
    const auto colour = [&](const auto& text, rendering::path::Rgba8& to, std::string_view path) {
        if (!text.has_value()) {
            return;
        }
        if (const auto parsed = chart_color_from_text(*text)) {
            to = *parsed;
        } else {
            sink.bad_name(path, "colour", *text);
        }
    };
    colour(geo.low, out.scale.low, "options.geo.low");
    colour(geo.high, out.scale.high, "options.geo.high");
    colour(geo.noDataColor, out.scale.no_data, "options.geo.noDataColor");
    if (geo.min.has_value()) {
        out.scale.min = static_cast<double>(*geo.min);
    }
    if (geo.max.has_value()) {
        out.scale.max = static_cast<double>(*geo.max);
    }
    set(geo.reverse, out.scale.reverse);
    if (geo.ranges.has_value()) {
        out.scale.use_ranges = !geo.ranges->empty();
        for (const auto& r : *geo.ranges) {
            HeatmapRange range;
            range.from = r.from;
            range.to = r.to;
            if (const auto parsed = chart_color_from_text(r.color)) {
                range.color = *parsed;
            } else {
                sink.bad_name("options.geo.ranges", "colour", r.color);
            }
            if (r.name.has_value()) {
                range.name = *r.name;
            }
            out.scale.ranges.push_back(std::move(range));
        }
    }
    set(geo.maxRadius, out.bubble.max_radius);
    set(geo.minRadius, out.bubble.min_radius);
    set(geo.cluster, out.cluster.enabled);
    set(geo.clusterSize, out.cluster.cell);
    if (geo.clusterShape.has_value() &&
        !map_cluster_shape_from_name(*geo.clusterShape, out.cluster.shape)) {
        sink.bad_name("options.geo.clusterShape", "cluster shape", *geo.clusterShape);
    }
    if (geo.clusterMin.has_value() && *geo.clusterMin > 0) {
        out.cluster.min_points = static_cast<std::size_t>(*geo.clusterMin);
    }
    set(geo.straight, out.straight_arcs);
    set(geo.beads, out.beads);
    set(geo.flowBeads, out.flow_beads);
    set(geo.flowPeriod, out.flow_period_ms);
    if (geo.flowLabel.has_value()) {
        out.flow_label = *geo.flowLabel;
    }
    set(geo.loading, out.loading);
    if (geo.loadingText.has_value()) {
        out.loading_text = *geo.loadingText;
    }
    if (geo.noDataText.has_value()) {
        out.no_data_text = *geo.noDataText;
    }
    set(geo.noData, out.no_data_enabled);
    return result;
}

} // namespace tessera::ui::chart

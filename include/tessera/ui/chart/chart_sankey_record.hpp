// SPDX-License-Identifier: MIT
//
// The bridge from the typed `options`, `series` and `type` props of `Chart.tsx` to a `SankeySpec`
// (ADR-103 records, docs/reference/chart-options-typed.md section 5.6), the Sankey sibling of
// `chart_spec_from_records` and `map_spec_from_records`. The generated aggregates are read by
// member name, so this header names no generated type; a member the TSX type lacks is a compile
// error at the call. The mapping is total and never throws: an omitted member keeps the C++ default
// of `SankeyChartOptions`, and a name or colour that does not parse is a
// `TESSERA_CHART_RECORD_VALUE` diagnostic (Error for the chart `type`, Warning for the rest, the
// member keeps its default).
//
// Data: every series' `nodes` and `links` are concatenated in order. A node without `color` takes
// `options.colors` cycled by node index, else the theme palette. Shared groups: `theme.mode`,
// `tooltip.enabled`, `dataLabels.enabled` (the node labels), `animations` and `colors`; the
// diagram's own options are in `options.sankey`.

#pragma once

#include "tessera/ui/chart/chart_record.hpp"
#include "tessera/ui/chart/sankey_chart.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

struct SankeyRecordResult {
    SankeySpec spec;
    std::vector<ChartDiagnostic> diagnostics;
};

// True for the `type` name this header maps: "sankey".
[[nodiscard]] inline bool is_sankey_type_name(std::string_view type) noexcept {
    return type == "sankey";
}

template<class Options, class SeriesList>
[[nodiscard]] SankeyRecordResult
sankey_spec_from_records(std::string_view type, const Options& options, const SeriesList& series) {
    using namespace record_detail;
    SankeyRecordResult result;
    Sink sink(result.diagnostics);
    SankeyChartOptions& out = result.spec.options;
    if (!is_sankey_type_name(type)) {
        sink.bad_name("type", "Sankey type", type, ChartDiagnosticSeverity::Error);
    }

    if (options.theme.has_value()) {
        ChartThemeMode mode = ChartThemeMode::Light;
        set_named(options.theme->mode, mode, chart_theme_mode_from_name, sink, "options.theme.mode",
                  "theme mode");
        out.dark = mode == ChartThemeMode::Dark;
    }
    if (options.tooltip.has_value()) {
        set(options.tooltip->enabled, out.tooltip);
    }
    if (options.dataLabels.has_value()) {
        set(options.dataLabels->enabled, out.labels);
    }
    if (options.animations.has_value()) {
        const auto& in = *options.animations;
        out.animations.enabled = true; // naming the group turns the animation on
        set(in.enabled, out.animations.enabled);
        set(in.speed, out.animations.dynamic_speed_ms);
        set(in.delay, out.animations.delay_ms);
        set(in.dynamic, out.animations.dynamic);
    }
    std::vector<rendering::path::Rgba8> colors;
    if (options.colors.has_value()) {
        for (const std::string& text : *options.colors) {
            if (const auto color = chart_color_from_text(text)) {
                colors.push_back(*color);
            } else {
                sink.bad_name("options.colors", "colour", text);
            }
        }
    }
    if (options.sankey.has_value()) {
        const auto& in = *options.sankey;
        set_named(in.align, out.align, sankey_align_from_name, sink, "options.sankey.align",
                  "alignment");
        set(in.nodeWidth, out.node_width);
        set(in.nodePadding, out.node_padding);
        set(in.loops, out.loop_back_edges);
        set(in.gradient, out.gradient);
        set(in.linkOpacity, out.link_opacity);
        set(in.showValues, out.show_values);
    }

    SankeyData& data = result.spec.data;
    for (const auto& item : series) {
        if (item.nodes.has_value()) {
            for (const auto& n : *item.nodes) {
                SankeyNode node;
                node.id = n.id;
                if (n.label.has_value()) {
                    node.label = *n.label;
                }
                const std::size_t index = data.nodes.size();
                node.color = sankey_node_palette_color(index, colors, out.dark);
                if (n.color.has_value()) {
                    if (const auto parsed = chart_color_from_text(*n.color)) {
                        node.color = *parsed;
                    } else {
                        sink.bad_name("series.nodes.color", "colour", *n.color);
                    }
                }
                data.nodes.push_back(std::move(node));
            }
        }
        if (item.links.has_value()) {
            for (const auto& l : *item.links) {
                data.links.push_back(SankeyLink{l.source, l.target, static_cast<double>(l.value)});
            }
        }
    }
    return result;
}

} // namespace tessera::ui::chart

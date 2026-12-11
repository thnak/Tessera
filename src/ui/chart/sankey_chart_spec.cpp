// SPDX-License-Identifier: MIT
//
// The non-drawing half of sankey_chart.hpp: validation, names, the node palette and the text
// alternative.

#include "tessera/ui/chart/chart_text.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/sankey_chart.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::chart {
namespace {

void option_warning(std::vector<ChartDiagnostic>& out, const char* path, const char* message) {
    out.push_back(ChartDiagnostic{ChartDiagnosticSeverity::Warning, std::string(kChartSankeyOption),
                                  path, message});
}

bool unit_interval(float v) {
    return std::isfinite(v) && v >= 0.0f && v <= 1.0f;
}

const std::string& node_name(const SankeyNodeLayout& n) {
    return n.label.empty() ? n.id : n.label;
}

} // namespace

std::vector<ChartDiagnostic> validate_sankey_spec(const SankeySpec& spec) {
    std::vector<ChartDiagnostic> out;
    const SankeyChartOptions& o = spec.options;
    if (!(std::isfinite(o.node_width) && o.node_width > 0.0f)) {
        option_warning(out, "options.sankey.nodeWidth",
                       "the node width must be a finite number above 0; 16 is used");
    }
    if (!(std::isfinite(o.node_padding) && o.node_padding >= 0.0f)) {
        option_warning(out, "options.sankey.nodePadding",
                       "the node padding must be a finite number of at least 0; 8 is used");
    }
    if (!unit_interval(o.link_opacity)) {
        option_warning(out, "options.sankey.linkOpacity",
                       "the link opacity must be between 0 and 1; it is clamped");
    }
    if (!unit_interval(o.hover_dim)) {
        option_warning(out, "options.sankey.hoverDim",
                       "the hover dim must be between 0 and 1; it is clamped");
    }
    SankeyOptions layout_options;
    layout_options.width = 1.0f;
    layout_options.height = 1.0f;
    layout_options.loop_back_edges = o.loop_back_edges;
    for (const SankeyDiagnostic& d : layout_sankey(spec.data, layout_options).diagnostics) {
        out.push_back(ChartDiagnostic{ChartDiagnosticSeverity::Warning, std::string(d.code),
                                      "series." + d.path, d.message});
    }
    return out;
}

std::optional<SankeyAlign> sankey_align_from_name(std::string_view name) noexcept {
    if (name == "left") {
        return SankeyAlign::Left;
    }
    if (name == "right") {
        return SankeyAlign::Right;
    }
    if (name == "center") {
        return SankeyAlign::Center;
    }
    if (name == "justify") {
        return SankeyAlign::Justify;
    }
    return std::nullopt;
}

path::Rgba8 sankey_node_palette_color(std::size_t index, std::span<const path::Rgba8> colors,
                                      bool dark) {
    if (!colors.empty()) {
        return colors[index % colors.size()];
    }
    ChartOptions options;
    options.theme.mode = dark ? ChartThemeMode::Dark : ChartThemeMode::Light;
    const OptionsChartPalette palette = options_chart_palette(options);
    return palette.series[index % palette.series.size()];
}

std::string describe_sankey(const SankeyLayout& layout, const ChartNumberFormat& format) {
    const ChartLabelFormat label{format, nullptr, nullptr};
    std::string text = "Sankey diagram, " + std::to_string(layout.nodes.size()) +
                       (layout.nodes.size() == 1 ? " node, " : " nodes, ") +
                       std::to_string(layout.links.size()) +
                       (layout.links.size() == 1 ? " link" : " links");
    const std::size_t shown = std::min(layout.links.size(), kMaxSankeyDescribedLinks);
    for (std::size_t i = 0; i < shown; ++i) {
        const SankeyLinkLayout& k = layout.links[i];
        text += i == 0 ? ". " : "; ";
        text += node_name(layout.nodes[k.source]);
        text += " to ";
        text += node_name(layout.nodes[k.target]);
        text += ' ';
        text += format_chart_label(k.value, label, 2);
    }
    if (shown < layout.links.size()) {
        text += "; and " + std::to_string(layout.links.size() - shown) + " more";
    }
    return text;
}

std::string sankey_data_table_text(const SankeyLayout& layout, const ChartNumberFormat& format) {
    const ChartLabelFormat label{format, nullptr, nullptr};
    std::string text = "Source\tTarget\tValue";
    for (const SankeyLinkLayout& k : layout.links) {
        text += '\n';
        text += node_name(layout.nodes[k.source]);
        text += '\t';
        text += node_name(layout.nodes[k.target]);
        text += '\t';
        text += format_chart_label(k.value, label, 2);
    }
    return text;
}

} // namespace tessera::ui::chart

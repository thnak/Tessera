// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_sankey_text.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {
namespace {

struct Candidate {
    int layer = 0;
    float mid_y = 0.0f;
    std::size_t node = 0;
};

std::string node_text(const SankeyNodeLayout& node, const SankeyTextOptions& o) {
    std::string text = node.label.empty() ? node.id : node.label;
    if (o.show_values) {
        text += "  " + format_chart_label(node.value,
                                          ChartLabelFormat{o.value_format, nullptr, nullptr}, 2);
    }
    return text;
}

} // namespace

std::vector<ChartTextRun> sankey_text_runs(const SankeyLayout& layout, const SankeyTextOptions& o,
                                           const ChartTextContext& context,
                                           const ChartTextPalette& palette) {
    std::vector<ChartTextRun> runs;
    if (context.backend == nullptr || layout.nodes.empty()) {
        return runs;
    }
    const ChartTextBackend& backend = *context.backend;
    const float scale = context.scale > 0.0f ? context.scale : 1.0f;
    const float px = o.font_size * scale;
    const float ascent = backend.ascent(px);
    const float descent = backend.descent(px);
    const float line = ascent + descent;
    const float gap = o.gap * scale;
    const float margin = 2.0f * scale;
    const float width = o.width > 0.0f ? o.width : 1.0e9f;

    std::vector<Candidate> order;
    order.reserve(layout.nodes.size());
    for (std::size_t i = 0; i < layout.nodes.size(); ++i) {
        const SankeyNodeLayout& n = layout.nodes[i];
        order.push_back({n.layer, n.y + 0.5f * n.height, i});
    }
    std::ranges::stable_sort(order, [](const Candidate& a, const Candidate& b) {
        return a.layer != b.layer ? a.layer < b.layer : a.mid_y < b.mid_y;
    });

    int column = -1;
    float last_bottom = 0.0f;
    for (const Candidate& c : order) {
        if (c.layer != column) {
            column = c.layer;
            last_bottom = -1.0e30f;
        }
        const float top = c.mid_y - 0.5f * line;
        if (top < last_bottom) {
            continue;
        }
        const SankeyNodeLayout& n = layout.nodes[c.node];
        std::string text = node_text(n, o);
        if (text.empty()) {
            continue;
        }
        const float w = backend.width(text, px);
        const float right_x = n.x + n.width + gap;
        const float left_x = n.x - gap;
        const bool prefer_right = n.x + 0.5f * n.width < 0.5f * width;
        const bool fits_right = right_x + w <= width - margin;
        const bool fits_left = left_x - w >= margin;
        bool right = prefer_right;
        if (prefer_right && !fits_right && fits_left) {
            right = false;
        } else if (!prefer_right && !fits_left && fits_right) {
            right = true;
        } else if (!fits_right && !fits_left) {
            const float room_right = width - margin - right_x;
            const float room_left = left_x - margin;
            right = room_right >= room_left;
            text = chart_text_fit(backend, text, px, std::max(room_right, room_left));
            if (text.empty()) {
                continue;
            }
        }
        runs.push_back(chart_text_run(
            std::move(text), px, right ? right_x : left_x, c.mid_y + 0.5f * (ascent - descent),
            right ? ChartTextAnchor::Start : ChartTextAnchor::End, palette.text));
        last_bottom = top + line;
    }
    return runs;
}

std::vector<std::string> sankey_tooltip_lines(const SankeyLayout& layout, SankeyHit hit,
                                              const ChartNumberFormat& format) {
    std::vector<std::string> lines;
    const ChartLabelFormat label{format, nullptr, nullptr};
    const auto name = [](const SankeyNodeLayout& n) { return n.label.empty() ? n.id : n.label; };
    if (hit.kind == SankeyHit::Kind::Node && hit.index < layout.nodes.size()) {
        const SankeyNodeLayout& n = layout.nodes[hit.index];
        lines.push_back(name(n));
        if (n.in_value > 0.0) {
            lines.push_back("In " + format_chart_label(n.in_value, label, 2));
        }
        if (n.out_value > 0.0) {
            lines.push_back("Out " + format_chart_label(n.out_value, label, 2));
        }
    } else if (hit.kind == SankeyHit::Kind::Link && hit.index < layout.links.size()) {
        const SankeyLinkLayout& k = layout.links[hit.index];
        const SankeyNodeLayout& s = layout.nodes[k.source];
        const SankeyNodeLayout& t = layout.nodes[k.target];
        lines.push_back(name(s) + " -> " + name(t));
        lines.push_back(format_chart_label(k.value, label, 2));
        if (s.out_value > 0.0) {
            const double share = std::round(1000.0 * k.value / s.out_value) / 10.0;
            lines.push_back(format_chart_label(share, ChartLabelFormat{}, 1) + "% of " + name(s));
        }
    }
    return lines;
}

} // namespace tessera::ui::chart

// SPDX-License-Identifier: MIT
//
// Sankey layout unit (chart_sankey.hpp): layers, alignment, heights, ordering, stacking,
// validation, cycles, determinism and the size/time sanity run.

#include "chart_sankey_support.hpp"

#include <chrono>
#include <cstdint>

namespace {

using namespace tessera::test::sankey;

void layers_and_heights() {
    const auto data = graph({"a", "b", "c"}, {{"a", "b", 10}, {"b", "c", 6}, {"a", "c", 4}});
    const auto l = chart::layout_sankey(data, options());
    expect(l.diagnostics.empty(), "a clean graph has no diagnostics");
    expect(l.layer_count == 3, "three layers");
    expect(layer_of(l, "a") == 0 && layer_of(l, "b") == 1 && layer_of(l, "c") == 2,
           "longest path puts c after b although a links to c directly");
    const auto* a = node_of(l, "a");
    const auto* b = node_of(l, "b");
    expect(a->value == 14.0 && b->value == 10.0 && b->in_value == 10.0 && b->out_value == 6.0,
           "node value is the larger of in and out");
    expect(near(a->height, 14.0 * l.scale) && near(b->height, 10.0 * l.scale),
           "node height is value times the shared scale");
    expect(near(l.links[0].width, 10.0 * l.scale) && near(l.links[1].width, 6.0 * l.scale),
           "link width is value times the shared scale");
    expect(near(a->height, 200.0), "the tightest column fills the height");
    expect(a->x == 0.0f && node_of(l, "c")->x == 400.0f - 16.0f, "columns span the width");
    expect(packed(l, 200.0f), "nodes stay inside the area without overlapping");
}

void alignment() {
    const auto data = graph({"a", "b", "c", "d", "s"},
                            {{"a", "b", 1}, {"b", "c", 1}, {"a", "d", 1}, {"s", "c", 1}});
    chart::SankeyOptions o = options();
    o.align = chart::SankeyAlign::Left;
    auto l = chart::layout_sankey(data, o);
    expect(layer_of(l, "d") == 1 && layer_of(l, "s") == 0 && layer_of(l, "c") == 2, "left");
    o.align = chart::SankeyAlign::Justify;
    l = chart::layout_sankey(data, o);
    expect(layer_of(l, "d") == 2 && layer_of(l, "s") == 0, "justify moves the sink d to the end");
    o.align = chart::SankeyAlign::Right;
    l = chart::layout_sankey(data, o);
    expect(layer_of(l, "d") == 2 && layer_of(l, "c") == 2 && layer_of(l, "b") == 1 &&
               layer_of(l, "a") == 0 && layer_of(l, "s") == 1,
           "right counts layers from the sinks");
    o.align = chart::SankeyAlign::Center;
    l = chart::layout_sankey(data, o);
    expect(layer_of(l, "s") == 1 && layer_of(l, "d") == 1, "center moves the source s next to c");
}

void crossings_are_reduced() {
    // Listed so that a plain input-order column would cross: a->y and b->x.
    const auto data = graph({"a", "b", "x", "y"}, {{"a", "y", 5}, {"b", "x", 5}});
    const auto l = chart::layout_sankey(data, options());
    expect(node_of(l, "y")->y < node_of(l, "x")->y, "barycentric ordering uncrosses the links");
    chart::SankeyOptions off = options();
    off.order_sweeps = 0;
    off.relax_iterations = 0;
    const auto crossed = chart::layout_sankey(data, off);
    expect(node_of(crossed, "x")->y < node_of(crossed, "y")->y,
           "with neither sweeps nor relaxation the input order stays");
}

void stacking() {
    const auto data = graph({"s", "t1", "t2", "u"},
                            {{"s", "t2", 3}, {"s", "t1", 5}, {"t1", "u", 2}, {"t2", "u", 1}});
    const auto l = chart::layout_sankey(data, options());
    for (std::size_t n = 0; n < l.nodes.size(); ++n) {
        float out_end = l.nodes[n].y;
        float in_end = l.nodes[n].y;
        std::vector<std::pair<float, float>> outs;
        std::vector<std::pair<float, float>> ins;
        for (const auto& link : l.links) {
            if (link.source == n) {
                outs.emplace_back(link.source_y, link.width);
            }
            if (link.target == n) {
                ins.emplace_back(link.target_y, link.width);
            }
        }
        std::ranges::sort(outs);
        std::ranges::sort(ins);
        for (const auto& [y, w] : outs) {
            expect(y >= out_end - 1e-3f, "outgoing ribbons do not overlap at the node");
            out_end = y + w;
        }
        for (const auto& [y, w] : ins) {
            expect(y >= in_end - 1e-3f, "incoming ribbons do not overlap at the node");
            in_end = y + w;
        }
        expect(out_end <= l.nodes[n].y + l.nodes[n].height + 1e-3f &&
                   in_end <= l.nodes[n].y + l.nodes[n].height + 1e-3f,
               "ribbons stay within the node height");
    }
    // s feeds t1 (5) and t2 (3); the ribbon to the upper target leaves higher.
    const auto* t1 = node_of(l, "t1");
    const auto* t2 = node_of(l, "t2");
    const auto* to_t1 = &l.links[1];
    const auto* to_t2 = &l.links[0];
    expect((t1->y < t2->y) == (to_t1->source_y < to_t2->source_y),
           "stacking order follows the targets' vertical order");
}

void validation() {
    auto data = graph({"a", "b", "a", "c"}, {{"a", "b", 1},
                                             {"a", "zz", 1},
                                             {"zz", "b", 1},
                                             {"b", "b", 1},
                                             {"a", "c", -2},
                                             {"b", "c", std::nan("")},
                                             {"b", "c", 7}});
    const auto l = chart::layout_sankey(data, options());
    expect(l.nodes.size() == 3, "the duplicate id is ignored");
    expect(l.links.size() == 2 && l.links[0].input_index == 0 && l.links[1].input_index == 6,
           "only the valid links remain");
    std::vector<std::string_view> codes;
    for (const auto& d : l.diagnostics) {
        codes.push_back(d.code);
    }
    expect(codes.size() == 6, "one diagnostic per problem");
    expect(l.diagnostics[0].code == chart::kChartSankeyDuplicateId &&
               l.diagnostics[0].path == "nodes[2].id",
           "duplicate id");
    expect(l.diagnostics[1].code == chart::kChartSankeyUnknownNode &&
               l.diagnostics[1].path == "links[1].target",
           "unknown target");
    expect(l.diagnostics[2].code == chart::kChartSankeyUnknownNode &&
               l.diagnostics[2].path == "links[2].source",
           "unknown source");
    expect(l.diagnostics[3].code == chart::kChartSankeySelfLink &&
               l.diagnostics[3].path == "links[3]",
           "self link");
    expect(l.diagnostics[4].code == chart::kChartSankeyValue &&
               l.diagnostics[5].code == chart::kChartSankeyValue,
           "negative and NaN values");
    expect(chart::kChartSankeyCycle == "TESSERA_CHART_SANKEY_CYCLE", "cycle code spelling");
    const auto empty = chart::layout_sankey({}, options());
    expect(empty.nodes.empty() && empty.layer_count == 0, "empty data lays out to nothing");
    const auto flat = chart::layout_sankey(graph({"a", "b"}, {{"a", "b", 0}}), options());
    expect(flat.links.size() == 1 && flat.links[0].width == 0.0f,
           "a zero link is kept with no width");
    const auto zero = chart::layout_sankey(graph({"a", "b"}, {{"a", "b", 3}}), options(0.0f, 0.0f));
    expect(zero.scale == 0.0f && zero.nodes[0].height == 0.0f, "a zero area gives empty nodes");
}

void cycles() {
    const auto data = graph({"a", "b", "c"}, {{"a", "b", 4}, {"b", "c", 4}, {"c", "a", 2}});
    auto l = chart::layout_sankey(data, options());
    expect(l.diagnostics.size() == 1 && l.diagnostics[0].code == chart::kChartSankeyCycle &&
               l.diagnostics[0].path == "links[2]",
           "the edge that closes the cycle is reported");
    expect(l.links.size() == 2 && l.layer_count == 3, "the back edge is dropped");
    chart::SankeyOptions o = options();
    o.loop_back_edges = true;
    l = chart::layout_sankey(data, o);
    expect(l.diagnostics.size() == 1 && l.links.size() == 3 && l.links[2].loop && !l.links[0].loop,
           "the back edge is kept as a loop and still reported");
    expect(l.layer_count == 3 && layer_of(l, "a") == 0 && layer_of(l, "c") == 2,
           "a loop does not change the layers");
    const auto self =
        chart::layout_sankey(graph({"a", "b"}, {{"a", "b", 1}, {"b", "a", 1}}), options());
    expect(self.links.size() == 1, "a two-node cycle loses one edge");
    expect(self.diagnostics.size() == 1, "and reports it once");
}

chart::SankeyData big_graph(std::size_t nodes, std::size_t links) {
    chart::SankeyData data;
    for (std::size_t i = 0; i < nodes; ++i) {
        data.nodes.push_back({"n" + std::to_string(i), "", {1, 2, 3, 255}});
    }
    std::uint64_t state = 12345;
    const auto next = [&] {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::size_t>(state >> 33);
    };
    for (std::size_t k = 0; k < links; ++k) {
        const std::size_t from = next() % (nodes - 1);
        const std::size_t to = from + 1 + next() % std::min<std::size_t>(60, nodes - 1 - from);
        data.links.push_back({"n" + std::to_string(from), "n" + std::to_string(to),
                              1.0 + static_cast<double>(next() % 9)});
    }
    return data;
}

void large_and_deterministic() {
    const auto data = big_graph(1000, 10000);
    chart::SankeyOptions o = options(1600.0f, 4000.0f);
    o.node_padding = 2.0f;
    const auto start = std::chrono::steady_clock::now();
    const auto first = chart::layout_sankey(data, o);
    const double ms =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::fprintf(stderr, "sankey 1000 nodes / 10000 links: %.1f ms\n", ms);
    expect(ms < 5000.0, "1,000 nodes and 10,000 links lay out in well under 5 s");
    expect(first.nodes.size() == 1000 && first.links.size() == 10000 && first.diagnostics.empty(),
           "all nodes and links are kept");
    expect(packed(first, 4000.0f), "no overlaps and everything inside the area");
    expect(same_layout(first, chart::layout_sankey(data, o)),
           "the same input gives the same layout");
    chart::SankeyOptions more = o;
    more.relax_iterations = 1000;
    more.order_sweeps = 1000;
    expect(packed(chart::layout_sankey(data, more), 4000.0f),
           "iteration counts are clamped and stay valid");
}

} // namespace

int main() {
    layers_and_heights();
    alignment();
    crossings_are_reduced();
    stacking();
    validation();
    cycles();
    large_and_deterministic();
    if (g_failures == 0) {
        std::printf("chart_sankey: all checks passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}

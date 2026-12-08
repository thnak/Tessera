// SPDX-License-Identifier: MIT
//
// Sankey text (chart_sankey_text.hpp): node labels beside their nodes, flipping and trimming at the
// edges, the per-column overlap rule, values, the hover readout and the raster overlay. A block
// font makes every width exact.

#include "chart_sankey_support.hpp"
#include "chart_text_support.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_sankey_text.hpp"

#include <algorithm>
#include <expected>
#include <string>

namespace {

namespace ct = tessera::test::chart_text;
namespace sk = tessera::test::sankey;
namespace chart = tessera::ui::chart;
using ct::expect;

class NullRasterizer final : public tessera::rendering::path::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "null";
    }
    [[nodiscard]] std::expected<tessera::rendering::path::RasterStats,
                                tessera::rendering::path::RasterError>
    rasterize(std::span<const tessera::rendering::path::PathShape>,
              const tessera::rendering::path::RasterTarget&) override {
        return tessera::rendering::path::RasterStats{};
    }
};

chart::SankeyData flow() {
    return sk::graph({"a", "b", "c", "d"},
                     {{"a", "b", 10}, {"a", "c", 5}, {"b", "d", 10}, {"c", "d", 5}});
}

chart::SankeyOptions layout_options(float width = 300.0f, float height = 200.0f) {
    chart::SankeyOptions o;
    o.width = width;
    o.height = height;
    return o;
}

const chart::ChartTextRun* named(const std::vector<chart::ChartTextRun>& runs, const char* text) {
    return ct::find_run(runs, text);
}

void sides() {
    ct::BlockBackend backend;
    const auto layout = chart::layout_sankey(flow(), layout_options());
    chart::SankeyTextOptions o;
    o.width = 300.0f;
    const auto pal = chart::companion_text_palette(false);
    const auto runs = chart::sankey_text_runs(layout, o, {&backend, 1.0f}, pal);
    expect(runs.size() == 4, "one label per node");
    const auto* a = named(runs, "a");
    const auto* d = named(runs, "d");
    const auto& na = layout.nodes[0];
    const auto& nd = layout.nodes[3];
    expect(a != nullptr && a->anchor == chart::ChartTextAnchor::Start &&
               ct::near(a->x, na.x + na.width + 6.0) &&
               ct::near(a->y, na.y + 0.5 * na.height + 0.5 * (8.8 - 2.2)),
           "a source label sits right of its node, centred on it");
    expect(d != nullptr && d->anchor == chart::ChartTextAnchor::End && ct::near(d->x, nd.x - 6.0),
           "a sink label sits left of its node");
    expect(a->color.r == pal.text.r, "labels use the text colour");
}

void values_and_ids() {
    ct::BlockBackend backend;
    auto data = flow();
    data.nodes[0].label.clear(); // the id stands in
    data.nodes[1].label = "Bee";
    const auto layout = chart::layout_sankey(data, layout_options());
    chart::SankeyTextOptions o;
    o.width = 300.0f;
    o.show_values = true;
    o.value_format.prefix = "$";
    const auto runs =
        chart::sankey_text_runs(layout, o, {&backend, 1.0f}, chart::companion_text_palette(true));
    expect(named(runs, "a  $15") != nullptr, "the id and the value");
    expect(named(runs, "Bee  $10") != nullptr, "the label and the value");
}

void flipping_and_trimming() {
    ct::BlockBackend backend;
    const auto layout = chart::layout_sankey(flow(), layout_options(120.0f, 100.0f));
    chart::SankeyTextOptions o;
    o.width = 120.0f;
    o.font_size = 11.0f;
    const auto pal = chart::companion_text_palette(false);
    for (const auto& run : chart::sankey_text_runs(layout, o, {&backend, 1.0f}, pal)) {
        const float w = backend.width(run.text, run.px);
        const float left = run.anchor == chart::ChartTextAnchor::Start ? run.x : run.x - w;
        expect(left >= 1.9f && left + w <= 120.0f - 1.9f, "labels stay inside the raster");
    }
    auto data = flow();
    data.nodes[0].label = "an extremely long source label that cannot fit";
    const auto narrow = chart::layout_sankey(data, layout_options(120.0f, 100.0f));
    const auto runs = chart::sankey_text_runs(narrow, o, {&backend, 1.0f}, pal);
    const auto it =
        std::ranges::find_if(runs, [](const chart::ChartTextRun& r) { return r.text.size() > 10; });
    expect(it != runs.end() && it->text != data.nodes[0].label &&
               backend.width(it->text, it->px) <= 120.0f,
           "a label that fits on neither side is cut");
}

void overlap_rule() {
    ct::BlockBackend backend;
    chart::SankeyData data;
    data.nodes.push_back({"src", "src", {1, 2, 3, 255}});
    for (int i = 0; i < 6; ++i) {
        const std::string id = "t" + std::to_string(i);
        data.nodes.push_back({id, id, {1, 2, 3, 255}});
        data.links.push_back({"src", id, i == 0 ? 100.0 : 0.01});
    }
    chart::SankeyOptions lo = layout_options(300.0f, 200.0f);
    lo.node_padding = 1.0f;
    const auto layout = chart::layout_sankey(data, lo);
    chart::SankeyTextOptions o;
    o.width = 300.0f;
    const auto runs =
        chart::sankey_text_runs(layout, o, {&backend, 1.0f}, chart::companion_text_palette(false));
    expect(runs.size() < layout.nodes.size() && !runs.empty(),
           "labels of crowded nodes in one column are dropped");
    std::vector<float> ys;
    for (const auto& r : runs) {
        if (r.text != "src") {
            ys.push_back(r.y);
        }
    }
    std::ranges::sort(ys);
    expect(std::ranges::adjacent_find(ys, [](float a, float b) { return b - a < 11.0f; }) ==
               ys.end(),
           "kept labels do not touch");
    expect(chart::sankey_text_runs(layout, o, {}, chart::companion_text_palette(false)).empty(),
           "no backend, no runs");
}

void tooltips() {
    const auto layout = chart::layout_sankey(flow(), layout_options());
    const auto node = chart::sankey_tooltip_lines(layout, {chart::SankeyHit::Kind::Node, 1});
    expect(node.size() == 3 && node[0] == "b" && node[1] == "In 10" && node[2] == "Out 10",
           "a node readout");
    const auto source = chart::sankey_tooltip_lines(layout, {chart::SankeyHit::Kind::Node, 0});
    expect(source.size() == 2 && source[1] == "Out 15", "a source has no in value");
    const auto link = chart::sankey_tooltip_lines(layout, {chart::SankeyHit::Kind::Link, 0});
    expect(link.size() == 3 && link[0] == "a -> b" && link[1] == "10" && link[2] == "66.7% of a",
           "a link readout with its share of the source");
    chart::ChartNumberFormat money;
    money.prefix = "$";
    expect(chart::sankey_tooltip_lines(layout, {chart::SankeyHit::Kind::Link, 1}, money)[1] == "$5",
           "the value format applies");
    expect(chart::sankey_tooltip_lines(layout, {}).empty() &&
               chart::sankey_tooltip_lines(layout, {chart::SankeyHit::Kind::Node, 99}).empty(),
           "no hit or a bad index gives no lines");
}

void raster_overlay() {
    ct::BlockBackend backend;
    NullRasterizer rasterizer;
    const auto layout = chart::layout_sankey(flow(), layout_options());
    chart::SankeyTextOptions o;
    o.width = 300.0f;
    const auto runs =
        chart::sankey_text_runs(layout, o, {&backend, 1.0f}, chart::companion_text_palette(false));
    const auto scene = chart::make_sankey_scene(layout);
    chart::SankeyRaster raster(rasterizer, 300, 200);
    const auto ink = [&] {
        std::size_t n = 0;
        for (std::size_t i = 3; i < raster.pixels().size(); i += 4) {
            n += raster.pixels()[i] != 0 ? 1U : 0U;
        }
        return n;
    };
    expect(!raster.draw(scene).failed && ink() == 0, "the plain draw is blank here");
    expect(!raster.draw(scene, {}, {&backend, runs}).failed && ink() > 100,
           "text lands on the image");
}

} // namespace

int main() {
    sides();
    values_and_ids();
    flipping_and_trimming();
    overlap_rule();
    tooltips();
    raster_overlay();
    return ct::g_failures == 0 && sk::g_failures == 0 ? 0 : 1;
}

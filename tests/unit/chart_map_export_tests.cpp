// SPDX-License-Identifier: MIT
// Export of a map chart (docs/design/chart-map-family.md section 12): the SVG of every map type,
// the CSV with RFC 4180 quoting and formula guarding, and the PNG of the retained raster.

#include "chart_anim_support.hpp"
#include "chart_text_support.hpp"
#include "tessera/harness/image_compare.hpp"
#include "tessera/ui/chart/chart_export_png.hpp"
#include "tessera/ui/chart/chart_map_export.hpp"
#include "tessera/ui/chart/chart_map_raster.hpp"

#include <algorithm>
#include <cstdint>
#include <string>

namespace {

using namespace tessera::ui::chart;
using tessera::test::chart_anim::expect;
using tessera::test::chart_anim::finish;
using tessera::test::chart_anim::RecordingRasterizer;

tessera::test::chart_text::BlockBackend g_backend;

bool has(const std::string& s, const char* part) {
    return s.find(part) != std::string::npos;
}

std::size_t count(const std::string& s, const char* part) {
    std::size_t n = 0;
    for (std::size_t at = s.find(part); at != std::string::npos; at = s.find(part, at + 1)) {
        ++n;
    }
    return n;
}

MapSpec choropleth() {
    MapSpec s;
    s.options.title = "Harvest <2026> & more";
    s.data = {{"ALD", 10}, {"BRN", 40}, {"COR", 25}, {"DUN", 5}, {"EMB", 60},
              {"FAL", 33}, {"GLE", 12}, {"HAR", 48}, {"IVY", 20}};
    return s;
}

void svg() {
    const MapPack& pack = *map_sample_pack();
    const MapDrillState drill("isles", "isles");
    const ChartTextContext text{&g_backend, 1.0f};
    MapSpec s = choropleth();
    const std::string a = map_to_svg(s, pack, drill, 400, 300, text);
    expect(a.rfind("<svg ", 0) == 0 && has(a, "viewBox=\"0 0 400 300\"") && has(a, "</svg>"),
           "a standalone svg of the requested size");
    expect(has(a, "<title>Harvest &lt;2026&gt; &amp; more</title>") &&
               has(a, "<desc>Choropleth map of isles"),
           "title and description, escaped");
    expect(count(a, "<path ") == 9 + 0 && has(a, "fill-rule=\"evenodd\""), "one path per region");
    expect(has(a, "<text "), "text with a backend");
    expect(map_to_svg(s, pack, drill, 400, 300, text) == a, "deterministic bytes");
    expect(!has(map_to_svg(s, pack, drill, 400, 300), "<text "), "no text without a backend");
    MapSvgOptions bg;
    bg.background = {255, 255, 255, 255};
    expect(has(map_to_svg(s, pack, drill, 400, 300, text, bg), "<rect width=\"400\""),
           "background");

    s.options.layout = MapLayout::Hex;
    const std::string hexed = map_to_svg(s, pack, drill, 400, 300, text);
    expect(hexed != a && count(hexed, "<path ") == 9, "the hex layout exports the cells");
    s.options.layout = MapLayout::Boundary;

    s.kind = MapKind::Bubble;
    expect(count(map_to_svg(s, pack, drill, 400, 300, text), "<circle ") >= 9,
           "bubbles are circles");
    s.kind = MapKind::Arcs;
    s.data.clear();
    s.flows = {{"port-ald", "port-ivy", 100, "", false, {}},
               {"port-brn", "port-gle", 40, "", false, {}}};
    const std::string arcs = map_to_svg(s, pack, drill, 400, 300, text);
    expect(has(arcs, "fill=\"none\" stroke=") && has(arcs, "<circle "),
           "arcs and endpoint markers");
    s.options.dark = true;
    expect(map_to_svg(s, pack, drill, 400, 300, text) != arcs,
           "the dark theme changes the colours");

    MapSpec cl;
    cl.kind = MapKind::Bubble;
    cl.data = {{"port-ald", 10}, {"port-gle", 30}, {"port-brn", 5}};
    cl.options.cluster.enabled = true;
    cl.options.cluster.cell = 2000.0f;
    const std::string merged = map_to_svg(cl, pack, drill, 400, 300, text);
    expect(has(merged, ">3</text>"), "a cluster carries its count");
}

void csv() {
    const MapPack& pack = *map_sample_pack();
    MapSpec s = choropleth();
    const std::string c = map_to_csv(s, pack);
    expect(c.rfind("Region,Key,Value\n", 0) == 0, "a header row");
    expect(has(c, "Aldmoor,ALD,10\n") || has(c, "ALD,10\n"), "a data row");
    expect(count(c, "\n") == 10, "header and nine regions");
    s.data = {{"ALD", -5}};
    expect(has(map_to_csv(s, pack), "ALD,-5\n"), "a negative value is a number, not guarded");
    MapSpec arcs;
    arcs.kind = MapKind::Arcs;
    arcs.flows = {{"port-ald", "port-ivy", 100, "", false, {}}};
    expect(map_to_csv(arcs, pack, ';').rfind("From;To;Value\n", 0) == 0,
           "separator and flow header");
    MapSpec empty;
    empty.geometry = "nowhere";
    expect(map_to_csv(empty, pack).empty(), "an unknown geometry has no table");
}

void png() {
    RecordingRasterizer rec;
    MapConfig config;
    config.width = 200;
    config.height = 150;
    config.spec = choropleth();
    config.background = {255, 255, 255, 255};
    MapChartRaster raster(rec, config);
    (void)raster.update();
    auto encoded = map_export_png(raster);
    expect(encoded.has_value() && encoded->size() > 8 && encoded->substr(1, 3) == "PNG",
           "the raster encodes as PNG");
    auto decoded = tessera::harness::decode_png(std::span<const std::uint8_t>(
        reinterpret_cast<const std::uint8_t*>(encoded->data()), encoded->size()));
    expect(decoded.has_value() && decoded->width == 200 && decoded->height == 150,
           "the size round-trips");
}

} // namespace

int main() {
    svg();
    csv();
    png();
    return finish("chart_map_export");
}

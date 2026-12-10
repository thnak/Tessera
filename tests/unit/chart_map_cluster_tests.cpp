// SPDX-License-Identifier: MIT
// Point clustering and hexbin aggregation (docs/design/chart-map-family.md section 12): the pure
// binning unit and its use by the bubble map scene.

#include "chart_map_support.hpp"
#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_map.hpp"
#include "tessera/ui/chart/chart_map_cluster.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {

using namespace tessera::ui::chart;
using tessera::test::chart_map::expect;
using tessera::test::chart_map::finish;
using tessera::test::chart_map::near;

tessera::test::chart_text::BlockBackend g_backend;

void binning() {
    MapClusterOptions o;
    o.enabled = true;
    o.cell = 10.0f;
    const std::vector<MapClusterPoint> pts{
        {{1, 1}, 2.0}, {{4, 3}, 3.0}, {{25, 5}, 1.0}, {{2, 8}, 5.0}, {{-4, 2}, 7.0}};
    const auto out = map_cluster_points(pts, o);
    // Cells (row, col): (-4,2) is col -1; (1,1) (4,3) (2,8) are col 0 row 0; (25,5) is col 2.
    expect(out.size() == 3, "three bins");
    expect(out[0].col == -1 && out[0].members.size() == 1,
           "ordered by row then column, a lone point stays");
    expect(out[1].members == std::vector<std::size_t>({0, 1, 3}), "members keep input order");
    expect(near(out[1].sum, 10.0) && near(out[1].center.x, 7.0 / 3.0) && near(out[1].center.y, 4.0),
           "sum and mean position");
    expect(out[2].col == 2, "the far point is its own bin");

    o.min_points = 4;
    expect(map_cluster_points(pts, o).size() == 5, "a thin bin does not merge: every point alone");
    o.min_points = 2;
    o.zoom = 4.0f;
    expect(map_cluster_points(pts, o).size() == 5,
           "zooming in shrinks the cell and splits clusters");
    o.zoom = 1.0f;
    o.cell = 100.0f;
    const auto one = map_cluster_points(pts, o);
    expect(one.size() == 2,
           "a big cell merges everything on the positive side; the negative point stays apart");
    expect(map_cluster_points({}, o).empty(), "no points, no bins");
    const std::vector<MapClusterPoint> bad{{{std::nanf(""), 1}, 1.0}, {{3, 3}, 1.0}};
    expect(map_cluster_points(bad, o).size() == 1, "a non-finite position is dropped");
    const auto again = map_cluster_points(pts, o);
    expect(again.size() == one.size() && again[1].members == one[1].members &&
               again[1].center.x == one[1].center.x,
           "the same input bins the same way");
}

void hex() {
    MapClusterOptions o;
    o.enabled = true;
    o.shape = MapClusterShape::Hex;
    o.cell = 20.0f;
    o.min_points = 1;
    const double size = 20.0 / std::sqrt(3.0);
    // The cell centres of axial (0,0) and (1,0) are 20 apart, so two points on those centres
    // bin apart and two points near one centre bin together.
    const std::vector<MapClusterPoint> pts{
        {{0, 0}, 1}, {{20, 0}, 1}, {{1, 1}, 1}, {{10, static_cast<float>(size * 1.5)}, 1}};
    const auto out = map_cluster_points(pts, o);
    expect(out.size() == 3, "hexagons separate the neighbours and join the near points");
    const auto cell = std::find_if(out.begin(), out.end(),
                                   [](const MapCluster& c) { return c.col == 0 && c.row == 0; });
    expect(cell != out.end() && cell->members == std::vector<std::size_t>({0, 2}),
           "the points near the centre share axial (0,0)");
    const auto poly = map_cluster_cell_polygon(*cell, o);
    expect(poly.size() == 6 && near(poly[0].x, 0.0) && near(poly[0].y, -size),
           "pointy-top cell polygon");
    MapClusterOptions grid;
    grid.cell = 10.0f;
    expect(map_cluster_cell_polygon(MapCluster{{}, 0, 2, 3, {}}, grid).size() == 4,
           "a grid cell has 4 corners");
    MapClusterShape shape = MapClusterShape::Grid;
    expect(map_cluster_shape_from_name("hex", shape) && shape == MapClusterShape::Hex &&
               !map_cluster_shape_from_name("tri", shape) &&
               map_cluster_shape_name(MapClusterShape::Grid) == "grid",
           "shape names");
}

MapSpec harbours(float cell, bool text) {
    (void)text;
    MapSpec s;
    s.kind = MapKind::Bubble;
    s.data = {{"port-ald", 10}, {"port-gle", 30}, {"port-brn", 5},
              {"port-emb", 8},  {"port-cor", 4},  {"port-ivy", 9}};
    s.options.cluster.enabled = true;
    s.options.cluster.cell = cell;
    return s;
}

void scene() {
    const MapPack& pack = *map_sample_pack();
    const MapDrillState drill("isles", "isles");
    const ChartTextContext text{&g_backend, 1.0f};
    const MapScene all = build_map_scene(harbours(2000.0f, true), pack, drill, 400, 300, text);
    std::vector<const MapItem*> bubbles;
    for (const MapItem& it : all.items) {
        if (it.kind == MapItemKind::Bubble) {
            bubbles.push_back(&it);
        }
    }
    expect(bubbles.size() == 1 && bubbles[0]->count == 6 && bubbles[0]->members.size() == 6,
           "a huge cell folds every place into one cluster");
    expect(near(bubbles[0]->value, 66.0) && bubbles[0]->value_text == "66", "the value is the sum");
    expect(bubbles[0]->title == "6 places" && bubbles[0]->id.rfind("cluster:", 0) == 0,
           "title and id");
    expect(std::any_of(all.labels.begin(), all.labels.end(),
                       [](const ChartTextRun& r) { return r.text == "6"; }),
           "the count is written on the bubble");
    const auto lines =
        map_tooltip_lines(all, static_cast<std::size_t>(bubbles[0] - all.items.data()));
    expect(lines.size() == 3 && lines[2] == "Click to zoom in", "the tooltip invites a zoom");

    const MapScene none = build_map_scene(harbours(2.0f, true), pack, drill, 400, 300, text);
    std::size_t n = 0;
    for (const MapItem& it : none.items) {
        n += it.kind == MapItemKind::Bubble && it.count == 1 ? 1 : 0;
    }
    expect(n == 6, "a tiny cell leaves every place alone");

    MapSpec off = harbours(2000.0f, true);
    off.options.cluster.enabled = false;
    const MapScene plain = build_map_scene(off, pack, drill, 400, 300, text);
    n = 0;
    for (const MapItem& it : plain.items) {
        n += it.kind == MapItemKind::Bubble ? 1 : 0;
    }
    expect(n == 6, "clustering off keeps the six bubbles");

    MapSpec hexed = harbours(2000.0f, true);
    hexed.options.cluster.shape = MapClusterShape::Hex;
    expect(build_map_scene(hexed, pack, drill, 400, 300, text).items.size() == all.items.size(),
           "the hex lattice also folds a huge cell");
    MapSpec rtl = harbours(2000.0f, true);
    rtl.options.rtl = true;
    const MapScene mirrored = build_map_scene(rtl, pack, drill, 400, 300, text);
    const auto count_label = [](const MapScene& s) {
        for (const ChartTextRun& r : s.labels) {
            if (r.text == "6") {
                return r.x;
            }
        }
        return -1.0f;
    };
    const auto bubble_x = [](const MapScene& s) {
        for (const MapItem& it : s.items) {
            if (it.count > 1) {
                return it.center.x;
            }
        }
        return -1.0f;
    };
    expect(near(count_label(mirrored), bubble_x(mirrored)) && near(count_label(all), bubble_x(all)),
           "the count stays on its bubble when mirrored");
}

} // namespace

int main() {
    binning();
    hex();
    scene();
    return finish("chart_map_cluster");
}

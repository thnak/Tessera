// SPDX-License-Identifier: MIT
// Hex and square tile maps, the layout registry and the outline morph
// (docs/design/chart-map-family.md section 6).

#include "chart_map_support.hpp"
#include "tessera/ui/chart/chart_map_hex.hpp"

#include <cmath>
#include <vector>

namespace {

using namespace tessera::ui::chart;
using tessera::rendering::path::PointF;
using tessera::test::chart_map::expect;
using tessera::test::chart_map::finish;
using tessera::test::chart_map::near;

const double kSqrt3 = std::sqrt(3.0);

void cells() {
    const PointF o{0, 0};
    const PointF c10 = map_cell_center(MapCellShape::Hex, 1, 0, 1.0f, o);
    const PointF c01 = map_cell_center(MapCellShape::Hex, 0, 1, 1.0f, o);
    const PointF c02 = map_cell_center(MapCellShape::Hex, 0, 2, 1.0f, o);
    expect(near(c10.x, kSqrt3) && near(c10.y, 0.0), "neighbours in a row are sqrt(3) apart");
    expect(near(c01.x, kSqrt3 / 2.0) && near(c01.y, 1.5), "odd rows shift half a cell right");
    expect(near(c02.x, 0.0) && near(c02.y, 3.0), "even rows realign");
    const std::vector<PointF> hex = map_cell_polygon(MapCellShape::Hex, 0, 0, 1.0f, o);
    expect(hex.size() == 6 && near(hex[0].x, 0.0) && near(hex[0].y, -1.0),
           "pointy-top: the first vertex is the top");
    bool round = true;
    for (const PointF& p : hex) {
        round = round && near(std::hypot(p.x, p.y), 1.0);
    }
    expect(round, "hex vertices sit on the circumradius");
    const PointF sq = map_cell_center(MapCellShape::Square, 1, 1, 1.0f, o);
    expect(near(sq.x, 2.0) && near(sq.y, 2.0), "square cells tile edge to edge");
    expect(map_cell_polygon(MapCellShape::Square, 0, 0, 1.0f, o).size() == 4, "square polygon");
}

void registry() {
    MapTileLayoutRegistry reg;
    std::vector<MatrixDiagnostic> diags;
    MapTileLayout ok{"tiles", MapCellShape::Hex, {{"A", 0, 0}, {"B", 1, 0}, {"C", 0, 1}}};
    expect(reg.register_layout(ok, &diags) && reg.find("tiles") != nullptr &&
               reg.find("x") == nullptr,
           "register and find");
    expect(!reg.register_layout(ok, &diags) && diags.size() == 1 && diags[0].code == kMapLayout,
           "duplicate id");
    expect(!reg.register_layout({"k", MapCellShape::Hex, {{"A", 0, 0}, {"A", 1, 0}}}, &diags),
           "duplicate key");
    expect(!reg.register_layout({"s", MapCellShape::Hex, {{"A", 0, 0}, {"B", 0, 0}}}, &diags),
           "shared coordinate");
    expect(!reg.register_layout({"e", MapCellShape::Hex, {}}, &diags), "no cells");
    expect(!reg.register_layout({"", MapCellShape::Hex, {{"A", 0, 0}}}, nullptr), "no id");
    expect(!reg.register_layout({"n", MapCellShape::Hex, {{"", 0, 0}}}, &diags), "empty key");
}

void tile_map() {
    const MapTileLayout layout{"tiles", MapCellShape::Hex, {{"A", 0, 0}, {"B", 1, 0}, {"C", 0, 1}}};
    MapTileOptions o;
    o.padding = 0.0f;
    o.gap = 0.0f;
    const MapTileMapLayout m =
        layout_tile_map(layout, {{"A", 1.0}, {"B", 2.0}, {"X", 5.0}}, o, {0, 0, 300, 300});
    expect(m.tiles.size() == 3 && m.cell_size > 0.0f, "one tile per cell");
    expect(m.tiles[0].has_value && m.tiles[1].has_value && !m.tiles[2].has_value,
           "joined by cell key");
    expect(m.tiles[2].color.r == o.scale.no_data.r && m.tiles[2].color.a == o.scale.no_data.a,
           "no data colour");
    expect(m.diagnostics.size() == 1 && m.diagnostics[0].code == kMapJoinUnmatched,
           "unknown keys are reported");
    expect(near(m.tiles[1].center.x - m.tiles[0].center.x, kSqrt3 * m.cell_size, 0.01) &&
               near(m.tiles[2].center.x - m.tiles[0].center.x, kSqrt3 / 2.0 * m.cell_size, 0.01) &&
               near(m.tiles[2].center.y - m.tiles[0].center.y, 1.5 * m.cell_size, 0.01),
           "the lattice follows the cell size");
    bool inside = true;
    for (const MapTile& t : m.tiles) {
        for (const PointF& p : t.polygon) {
            inside = inside && p.x >= -0.01f && p.x <= 300.01f && p.y >= -0.01f && p.y <= 300.01f;
        }
    }
    expect(inside, "the whole table fits the area");
    expect(tile_map_cell_at(m, m.tiles[1].center) == 1 &&
               tile_map_cell_at(m, {-50, -50}) == kMatrixNone,
           "hit testing");

    MapTileOptions gap = o;
    gap.gap = 4.0f;
    const MapTileMapLayout g = layout_tile_map(layout, {}, gap, {0, 0, 300, 300});
    expect(near(std::hypot(g.tiles[0].polygon[0].x - g.tiles[0].center.x,
                           g.tiles[0].polygon[0].y - g.tiles[0].center.y),
                g.cell_size - 2.0, 0.01),
           "the gap shrinks the drawn cell, not the lattice");

    MapTileLayout pixels{"pix", MapCellShape::Square, {{"A", 0, 0}, {"B", 1, 0}}};
    const MapTileMapLayout p = layout_tile_map(pixels, {{"A", 1.0}}, o, {0, 0, 200, 100});
    expect(p.tiles.size() == 2 && p.tiles[0].polygon.size() == 4 &&
               near(p.tiles[1].center.x - p.tiles[0].center.x, 2.0 * p.cell_size, 0.01),
           "square cells for pixel maps");
}

void morph() {
    const std::vector<PointF> sq{{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    const std::vector<PointF> r = map_resample_ring(sq, 8);
    expect(r.size() == 8 && near(r[0].x, 0.0) && near(r[1].x, 5.0) && near(r[1].y, 0.0) &&
               near(r[3].x, 10.0) && near(r[3].y, 5.0),
           "resampling is even by arc length");
    const std::vector<PointF> same(5, PointF{3, 4});
    const std::vector<PointF> d = map_resample_ring(same, 4);
    expect(d.size() == 4 && near(d[2].x, 3.0) && near(d[2].y, 4.0),
           "a degenerate ring repeats its point");
    expect(map_resample_ring({}, 4).empty() && map_resample_ring(sq, 0).empty(),
           "empty input or count");

    const std::vector<PointF> rotated{{10, 10}, {0, 10}, {0, 0}, {10, 0}};
    const std::vector<PointF> half = map_morph_ring(sq, rotated, 0.5, 8);
    bool untwisted = half.size() == 8;
    for (std::size_t i = 0; untwisted && i < 8; ++i) {
        untwisted = near(half[i].x, r[i].x) && near(half[i].y, r[i].y);
    }
    expect(untwisted, "a rotated start index does not twist the morph");

    const std::vector<PointF> hex = map_cell_polygon(MapCellShape::Hex, 0, 0, 20.0f, {100, 100});
    const std::vector<PointF> start = map_morph_ring(sq, hex, 0.0, 64);
    expect(start.size() == 64 && near(start[0].x, 0.0) && near(start[0].y, 0.0),
           "t = 0 is the first outline");
    const std::vector<PointF> end = map_morph_ring(sq, hex, 1.0, 64);
    double mx = 0.0;
    double my = 0.0;
    for (const PointF& p : end) {
        mx += p.x;
        my += p.y;
    }
    expect(near(mx / 64.0, 100.0, 0.5) && near(my / 64.0, 100.0, 0.5),
           "t = 1 lands on the second outline");
    const std::vector<PointF> clamped = map_morph_ring(sq, hex, 9.0, 64);
    expect(near(clamped[10].x, end[10].x) && near(clamped[10].y, end[10].y), "t is clamped");
    expect(map_morph_ring({}, hex, 0.5, 8).empty(), "an empty outline gives an empty morph");
}

} // namespace

int main() {
    cells();
    registry();
    tile_map();
    morph();
    return finish("chart_map_hex");
}

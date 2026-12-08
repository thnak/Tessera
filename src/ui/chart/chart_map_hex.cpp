// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_map_hex.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <utility>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

namespace {

constexpr double kSqrt3 = 1.73205080756887729353;
constexpr double kPi = 3.14159265358979323846;

void note(std::vector<MatrixDiagnostic>* out, std::string where, std::string message) {
    if (out != nullptr) {
        out->push_back({kMapLayout, std::move(where), std::move(message)});
    }
}

bool in_ring(const std::vector<path::PointF>& ring, path::PointF pt) noexcept {
    bool inside = false;
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const path::PointF& a = ring[i];
        const path::PointF& b = ring[j];
        if ((a.y > pt.y) != (b.y > pt.y) && pt.x < (static_cast<double>(b.x) - a.x) * (pt.y - a.y) /
                                                           (static_cast<double>(b.y) - a.y) +
                                                       a.x) {
            inside = !inside;
        }
    }
    return inside;
}

// Cell extent in cell-size units: width and height of the whole table's centres plus the shape.
struct Extent {
    double min_x = 0.0;
    double max_x = 0.0;
    double min_y = 0.0;
    double max_y = 0.0;
};

} // namespace

bool MapTileLayoutRegistry::register_layout(MapTileLayout layout,
                                            std::vector<MatrixDiagnostic>* diagnostics) {
    const std::string where = "layout[" + layout.id + "]";
    if (layout.id.empty() || layout.cells.empty()) {
        note(diagnostics, where, "a layout needs an id and at least one cell");
        return false;
    }
    if (find(layout.id) != nullptr) {
        note(diagnostics, where, "a layout with this id is already registered");
        return false;
    }
    std::set<std::string> keys;
    std::set<std::pair<int, int>> spots;
    for (std::size_t i = 0; i < layout.cells.size(); ++i) {
        const MapTileCell& c = layout.cells[i];
        const std::string at = where + ".cells[" + std::to_string(i) + "]";
        if (c.key.empty() || !keys.insert(c.key).second) {
            note(diagnostics, at + ".key", "cell keys must be non-empty and unique");
            return false;
        }
        if (!spots.insert({c.col, c.row}).second) {
            note(diagnostics, at, "two cells share one coordinate");
            return false;
        }
    }
    layouts_.push_back(std::move(layout));
    return true;
}

const MapTileLayout* MapTileLayoutRegistry::find(std::string_view id) const noexcept {
    for (const MapTileLayout& l : layouts_) {
        if (l.id == id) {
            return &l;
        }
    }
    return nullptr;
}

path::PointF map_cell_center(MapCellShape shape, int col, int row, float size,
                             path::PointF origin) noexcept {
    const double s = size;
    if (shape == MapCellShape::Square) {
        return {static_cast<float>(origin.x + 2.0 * s * col),
                static_cast<float>(origin.y + 2.0 * s * row)};
    }
    const double shift = (row & 1) != 0 ? 0.5 : 0.0; // odd rows sit half a cell right
    return {static_cast<float>(origin.x + kSqrt3 * s * (col + shift)),
            static_cast<float>(origin.y + 1.5 * s * row)};
}

std::vector<path::PointF> map_cell_polygon(MapCellShape shape, int col, int row, float size,
                                           path::PointF origin) {
    const path::PointF c = map_cell_center(shape, col, row, size, origin);
    std::vector<path::PointF> out;
    if (shape == MapCellShape::Square) {
        out = {{c.x - size, c.y - size},
               {c.x + size, c.y - size},
               {c.x + size, c.y + size},
               {c.x - size, c.y + size}};
        return out;
    }
    out.reserve(6);
    for (int i = 0; i < 6; ++i) {
        const double angle = kPi / 180.0 * (60.0 * i - 90.0); // pointy-top, first vertex at the top
        out.push_back({static_cast<float>(c.x + size * std::cos(angle)),
                       static_cast<float>(c.y + size * std::sin(angle))});
    }
    return out;
}

MapTileMapLayout layout_tile_map(const MapTileLayout& layout, const std::vector<MapDatum>& data,
                                 const MapTileOptions& options, const Rect& area) {
    MapTileMapLayout out;
    // Join through a throwaway geometry so keys, fuzzy matching and diagnostics are one code path.
    MapGeometry keys;
    keys.id = layout.id;
    keys.regions.reserve(layout.cells.size());
    for (const MapTileCell& c : layout.cells) {
        keys.regions.push_back({c.key, c.key, {}, {}});
    }
    MapJoin join = map_join(keys, data, options.join);
    out.diagnostics = std::move(join.diagnostics);

    // The unit extent of the table (size 1) fixes the scale.
    Extent e{std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest(),
             std::numeric_limits<double>::max(), std::numeric_limits<double>::lowest()};
    const double half_w = layout.shape == MapCellShape::Hex ? kSqrt3 / 2.0 : 1.0;
    for (const MapTileCell& c : layout.cells) {
        const path::PointF p = map_cell_center(layout.shape, c.col, c.row, 1.0f, {0.0f, 0.0f});
        e.min_x = std::min(e.min_x, p.x - half_w);
        e.max_x = std::max(e.max_x, p.x + half_w);
        e.min_y = std::min(e.min_y, p.y - 1.0);
        e.max_y = std::max(e.max_y, p.y + 1.0);
    }
    const double w = std::max(1.0, static_cast<double>(area.width) - 2.0 * options.padding);
    const double h = std::max(1.0, static_cast<double>(area.height) - 2.0 * options.padding);
    const double size = std::min(w / (e.max_x - e.min_x), h / (e.max_y - e.min_y));
    out.cell_size = static_cast<float>(std::max(0.0, size));
    const path::PointF origin{
        static_cast<float>(area.x + area.width / 2.0 - (e.min_x + e.max_x) / 2.0 * size),
        static_cast<float>(area.y + area.height / 2.0 - (e.min_y + e.max_y) / 2.0 * size)};
    // The gap shrinks the drawn polygon, not the lattice, so neighbours stay `gap` apart.
    const float drawn = std::max(0.0f, out.cell_size - options.gap / 2.0f);

    double lo = std::numeric_limits<double>::infinity();
    double hi = -lo;
    for (const std::size_t d : join.datum_of_region) {
        if (d != kMatrixNone) {
            lo = std::min(lo, data[d].value);
            hi = std::max(hi, data[d].value);
        }
    }
    if (lo > hi) {
        lo = 0.0;
        hi = 1.0;
    }
    out.min = options.scale.min.value_or(lo);
    out.max = options.scale.max.value_or(hi);

    out.tiles.reserve(layout.cells.size());
    for (std::size_t i = 0; i < layout.cells.size(); ++i) {
        const MapTileCell& c = layout.cells[i];
        MapTile t;
        t.cell = i;
        t.datum = join.datum_of_region[i];
        t.has_value = t.datum != kMatrixNone;
        t.value = t.has_value ? data[t.datum].value : 0.0;
        t.color = t.has_value ? heatmap_color(options.scale, t.value, out.min, out.max)
                              : options.scale.no_data;
        t.center = map_cell_center(layout.shape, c.col, c.row, out.cell_size, origin);
        t.polygon = map_cell_polygon(layout.shape, c.col, c.row, drawn, {0.0f, 0.0f});
        // map_cell_polygon placed it around the origin-relative centre; move it to the real one.
        const path::PointF rel = map_cell_center(layout.shape, c.col, c.row, drawn, {0.0f, 0.0f});
        for (path::PointF& p : t.polygon) {
            p.x += t.center.x - rel.x;
            p.y += t.center.y - rel.y;
        }
        out.tiles.push_back(std::move(t));
    }
    return out;
}

std::size_t tile_map_cell_at(const MapTileMapLayout& layout, path::PointF point) noexcept {
    for (std::size_t i = 0; i < layout.tiles.size(); ++i) {
        if (layout.tiles[i].polygon.size() >= 3 && in_ring(layout.tiles[i].polygon, point)) {
            return i;
        }
    }
    return kMatrixNone;
}

std::vector<path::PointF> map_resample_ring(std::span<const path::PointF> ring, std::size_t count) {
    std::vector<path::PointF> out;
    if (count == 0 || ring.empty()) {
        return out;
    }
    std::vector<double> at(ring.size() + 1, 0.0); // cumulative length, closing edge last
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const path::PointF& a = ring[i];
        const path::PointF& b = ring[(i + 1) % ring.size()];
        at[i + 1] =
            at[i] + std::hypot(static_cast<double>(b.x - a.x), static_cast<double>(b.y - a.y));
    }
    const double total = at.back();
    out.reserve(count);
    if (!(total > 0.0)) {
        out.assign(count, ring.front());
        return out;
    }
    std::size_t seg = 0;
    for (std::size_t k = 0; k < count; ++k) {
        const double d = total * static_cast<double>(k) / static_cast<double>(count);
        while (seg + 1 < ring.size() && at[seg + 1] <= d) {
            ++seg;
        }
        const double len = at[seg + 1] - at[seg];
        const double f = len > 0.0 ? (d - at[seg]) / len : 0.0;
        const path::PointF& a = ring[seg];
        const path::PointF& b = ring[(seg + 1) % ring.size()];
        out.push_back(
            {static_cast<float>(a.x + (b.x - a.x) * f), static_cast<float>(a.y + (b.y - a.y) * f)});
    }
    return out;
}

std::vector<path::PointF> map_morph_ring(std::span<const path::PointF> from,
                                         std::span<const path::PointF> to, double t,
                                         std::size_t count) {
    const std::vector<path::PointF> a = map_resample_ring(from, count);
    std::vector<path::PointF> b = map_resample_ring(to, count);
    if (a.empty() || b.empty()) {
        return {};
    }
    // Rotate b so its start matches a's: the smallest summed distance avoids a twisted morph.
    std::size_t best = 0;
    double best_sum = std::numeric_limits<double>::infinity();
    for (std::size_t shift = 0; shift < count; ++shift) {
        double sum = 0.0;
        for (std::size_t i = 0; i < count; ++i) {
            const path::PointF& q = b[(i + shift) % count];
            sum += std::hypot(static_cast<double>(q.x - a[i].x), static_cast<double>(q.y - a[i].y));
        }
        if (sum < best_sum) {
            best_sum = sum;
            best = shift;
        }
    }
    const double c = std::isfinite(t) ? std::clamp(t, 0.0, 1.0) : 1.0;
    std::vector<path::PointF> out;
    out.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
        const path::PointF& q = b[(i + best) % count];
        out.push_back({static_cast<float>(a[i].x + (q.x - a[i].x) * c),
                       static_cast<float>(a[i].y + (q.y - a[i].y) * c)});
    }
    return out;
}

} // namespace tessera::ui::chart

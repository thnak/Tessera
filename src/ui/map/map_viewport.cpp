// SPDX-License-Identifier: MIT

#include "tessera/ui/map/map_viewport.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::map {

namespace {
int round_edge(double v) {
    return static_cast<int>(std::floor(v + 0.5));
}
} // namespace

void MapViewport::clamp() noexcept {
    width = std::isfinite(width) ? std::max(width, 1.0) : 1.0;
    height = std::isfinite(height) ? std::max(height, 1.0) : 1.0;
    // The world must fill the view vertically, or the poles would show as empty bands.
    const double fill_zoom = std::log2(height / static_cast<double>(tile_size));
    const double lo = std::max(min_zoom, fill_zoom);
    zoom = std::isfinite(zoom) ? std::clamp(zoom, lo, std::max(lo, max_zoom)) : lo;
    center.lat = clamp_latitude(center.lat);
    center.lng = wrap_longitude(center.lng);
    WorldPoint c = project(center, zoom, tile_size);
    const double half = height / 2.0;
    const double size = world_size(zoom, tile_size);
    c.y = std::clamp(c.y, half, std::max(half, size - half));
    center = unproject(c, zoom, tile_size);
}

ScreenPoint MapViewport::to_screen(LatLng p) const noexcept {
    const WorldPoint c = project(center, zoom, tile_size);
    const WorldPoint w = project(p, zoom, tile_size);
    const double size = world_size(zoom, tile_size);
    double dx = w.x - c.x;
    // The nearest copy of the world, so a marker beside the antimeridian is drawn on the near side.
    dx -= size * std::floor(dx / size + 0.5);
    return {width / 2.0 + dx, height / 2.0 + (w.y - c.y)};
}

LatLng MapViewport::to_lat_lng(ScreenPoint p) const noexcept {
    const WorldPoint c = project(center, zoom, tile_size);
    return unproject({c.x + (p.x - width / 2.0), c.y + (p.y - height / 2.0)}, zoom, tile_size);
}

void MapViewport::pan_by(double dx, double dy) noexcept {
    if (!std::isfinite(dx) || !std::isfinite(dy)) {
        return;
    }
    WorldPoint c = project(center, zoom, tile_size);
    c.x -= dx;
    c.y -= dy;
    const double size = world_size(zoom, tile_size);
    c.x -= size * std::floor(c.x / size);
    center = unproject(c, zoom, tile_size);
    clamp();
}

void MapViewport::zoom_about(double new_zoom, ScreenPoint anchor) noexcept {
    const LatLng under = to_lat_lng(anchor);
    const double before = zoom;
    zoom = new_zoom;
    clamp();
    if (zoom == before) {
        return;
    }
    // Put `under` back at `anchor`: shift the centre by the drift of that point.
    const ScreenPoint now = to_screen(under);
    pan_by(anchor.x - now.x, anchor.y - now.y);
}

void MapViewport::fit_bounds(LatLng sw, LatLng ne, double padding) noexcept {
    const double pad = std::max(padding, 0.0);
    const double w = std::max(width - 2.0 * pad, 1.0);
    const double h = std::max(height - 2.0 * pad, 1.0);
    // Measure at zoom 0 and scale up: the span at zoom z is span0 * 2^z.
    const WorldPoint a = project(sw, 0.0, tile_size);
    WorldPoint b = project(ne, 0.0, tile_size);
    if (b.x < a.x) {
        b.x += static_cast<double>(tile_size); // box crossing the antimeridian
    }
    const double sx = std::max(b.x - a.x, 1e-9);
    const double sy = std::max(a.y - b.y, 1e-9);
    zoom = std::log2(std::min(w / sx, h / sy));
    const WorldPoint mid{(a.x + b.x) / 2.0, (a.y + b.y) / 2.0};
    center = unproject(mid, 0.0, tile_size);
    clamp();
}

int MapViewport::tile_zoom(int source_min, int source_max) const noexcept {
    return std::clamp(static_cast<int>(std::floor(zoom + 0.5)), source_min, source_max);
}

void MapViewport::visible_tiles(int z, std::vector<VisibleTile>& out, std::size_t max_tiles) const {
    const double scale = std::exp2(zoom - static_cast<double>(z));
    const double tile_px = static_cast<double>(tile_size) * scale;
    const WorldPoint c = project(center, zoom, tile_size);
    // Screen position of the world origin at the tile level's scale, then grid index ranges.
    const double ox = width / 2.0 - c.x;
    const double oy = height / 2.0 - c.y;
    const auto first_col = static_cast<std::int64_t>(std::floor(-ox / tile_px));
    const auto last_col = static_cast<std::int64_t>(std::ceil((width - ox) / tile_px)) - 1;
    const auto first_row = static_cast<std::int64_t>(std::floor(-oy / tile_px));
    const auto last_row = static_cast<std::int64_t>(std::ceil((height - oy) / tile_px)) - 1;
    const std::size_t start = out.size();
    for (std::int64_t row = first_row; row <= last_row; ++row) {
        if (!tile_row_valid(row, z)) {
            continue;
        }
        for (std::int64_t col = first_col; col <= last_col; ++col) {
            VisibleTile t;
            t.id = {z, wrap_tile_x(col, z), static_cast<std::int32_t>(row)};
            t.column = col;
            t.row = row;
            t.x0 = round_edge(ox + static_cast<double>(col) * tile_px);
            t.x1 = round_edge(ox + static_cast<double>(col + 1) * tile_px);
            t.y0 = round_edge(oy + static_cast<double>(row) * tile_px);
            t.y1 = round_edge(oy + static_cast<double>(row + 1) * tile_px);
            out.push_back(t);
        }
    }
    const double cx = width / 2.0;
    const double cy = height / 2.0;
    std::stable_sort(out.begin() + static_cast<std::ptrdiff_t>(start), out.end(),
                     [cx, cy](const VisibleTile& a, const VisibleTile& b) {
                         const double ax = (a.x0 + a.x1) / 2.0 - cx, ay = (a.y0 + a.y1) / 2.0 - cy;
                         const double bx = (b.x0 + b.x1) / 2.0 - cx, by = (b.y0 + b.y1) / 2.0 - cy;
                         return ax * ax + ay * ay < bx * bx + by * by;
                     });
    if (out.size() - start > max_tiles) {
        out.resize(start + max_tiles);
    }
}

} // namespace tessera::ui::map

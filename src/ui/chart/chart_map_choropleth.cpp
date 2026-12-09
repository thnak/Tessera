// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_map_choropleth.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

namespace {

double ring_area2(const std::vector<path::PointF>& ring) noexcept {
    double a = 0.0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const path::PointF& p = ring[i];
        const path::PointF& q = ring[(i + 1) % ring.size()];
        a += static_cast<double>(p.x) * q.y - static_cast<double>(q.x) * p.y;
    }
    return a;
}

path::PointF ring_centroid(const std::vector<path::PointF>& ring) noexcept {
    const double a2 = ring_area2(ring);
    double cx = 0.0;
    double cy = 0.0;
    if (std::fabs(a2) < 1e-9) {
        for (const path::PointF& p : ring) {
            cx += p.x;
            cy += p.y;
        }
        const double n = static_cast<double>(std::max<std::size_t>(ring.size(), 1));
        return {static_cast<float>(cx / n), static_cast<float>(cy / n)};
    }
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const path::PointF& p = ring[i];
        const path::PointF& q = ring[(i + 1) % ring.size()];
        const double cross = static_cast<double>(p.x) * q.y - static_cast<double>(q.x) * p.y;
        cx += (static_cast<double>(p.x) + q.x) * cross;
        cy += (static_cast<double>(p.y) + q.y) * cross;
    }
    return {static_cast<float>(cx / (3.0 * a2)), static_cast<float>(cy / (3.0 * a2))};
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

bool in_polygon(const std::vector<std::vector<path::PointF>>& rings, path::PointF pt) noexcept {
    if (rings.empty() || rings.front().size() < 3 || !in_ring(rings.front(), pt)) {
        return false;
    }
    for (std::size_t i = 1; i < rings.size(); ++i) {
        if (rings[i].size() >= 3 && in_ring(rings[i], pt)) {
            return false; // in a hole
        }
    }
    return true;
}

bool contains(const Rect& r, path::PointF p) noexcept {
    return p.x >= r.x && p.x <= r.x + r.width && p.y >= r.y && p.y <= r.y + r.height;
}

// Projects a ring; a ring with a hidden vertex is dropped whole (it straddles the globe's limb).
bool project_ring(const MapProjectionSpec& spec, const MapTransform& t,
                  const std::vector<MapLonLat>& in, std::vector<path::PointF>& out) {
    out.reserve(in.size());
    for (const MapLonLat& p : in) {
        const std::optional<MapXY> q = map_project(spec, p);
        if (!q) {
            out.clear();
            return false;
        }
        out.push_back(t.apply(*q));
    }
    return true;
}

} // namespace

ChoroplethLayout layout_choropleth(const MapGeometry& geometry, const std::vector<MapDatum>& data,
                                   const ChoroplethOptions& options, const Rect& area) {
    ChoroplethLayout out;
    out.projection = options.projection;
    MapJoin join = map_join(geometry, data, options.join);
    out.diagnostics = std::move(join.diagnostics);
    const std::vector<MapLonLat> points = map_geometry_points(geometry);
    out.transform = map_fit(options.projection, points, area, options.padding);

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

    out.regions.resize(geometry.regions.size());
    for (std::size_t i = 0; i < geometry.regions.size(); ++i) {
        ChoroplethRegion& r = out.regions[i];
        r.region = i;
        r.datum = join.datum_of_region[i];
        r.has_value = r.datum != kMatrixNone;
        r.value = r.has_value ? data[r.datum].value : 0.0;
        if (r.has_value) {
            const double span = out.max - out.min;
            r.t = span > 0.0 ? static_cast<float>(std::clamp((r.value - out.min) / span, 0.0, 1.0))
                             : 0.5f;
            r.color = heatmap_color(options.scale, r.value, out.min, out.max, &r.range);
        } else {
            r.color = options.scale.no_data;
        }
        double best_area = -1.0;
        float x0 = std::numeric_limits<float>::max();
        float y0 = x0;
        float x1 = std::numeric_limits<float>::lowest();
        float y1 = x1;
        for (const MapPolygon& poly : geometry.regions[i].polygons) {
            std::vector<std::vector<path::PointF>> rings;
            rings.reserve(poly.rings.size());
            for (std::size_t k = 0; k < poly.rings.size(); ++k) {
                std::vector<path::PointF> ring;
                if (!project_ring(options.projection, out.transform, poly.rings[k], ring)) {
                    if (k == 0) {
                        rings.clear();
                        break;
                    }
                    continue; // a hole that is partly hidden is skipped
                }
                rings.push_back(std::move(ring));
            }
            if (rings.empty()) {
                continue;
            }
            for (const path::PointF& p : rings.front()) {
                x0 = std::min(x0, p.x);
                x1 = std::max(x1, p.x);
                y0 = std::min(y0, p.y);
                y1 = std::max(y1, p.y);
            }
            const double a = std::fabs(ring_area2(rings.front()));
            if (a > best_area) {
                best_area = a;
                r.centroid = ring_centroid(rings.front());
            }
            r.polygons.push_back(std::move(rings));
        }
        r.visible = !r.polygons.empty();
        if (r.visible) {
            r.bounds = {x0, y0, x1 - x0, y1 - y0};
        }
    }
    return out;
}

std::size_t choropleth_region_at(const ChoroplethLayout& layout, path::PointF point) noexcept {
    for (std::size_t i = layout.regions.size(); i-- > 0;) {
        const ChoroplethRegion& r = layout.regions[i];
        if (!r.visible || !contains(r.bounds, point)) {
            continue;
        }
        for (const auto& poly : r.polygons) {
            if (in_polygon(poly, point)) {
                return i;
            }
        }
    }
    return kMatrixNone;
}

std::size_t choropleth_navigate(const ChoroplethLayout& layout, std::size_t from,
                                MapNavDirection direction) noexcept {
    std::vector<std::size_t> order;
    for (std::size_t i = 0; i < layout.regions.size(); ++i) {
        if (layout.regions[i].visible) {
            order.push_back(i);
        }
    }
    if (order.empty()) {
        return kMatrixNone;
    }
    // Reading order: rows of about equal centroid y, then x. Sorting on the raw pair keeps it
    // deterministic; ties fall back to the geometry index.
    std::ranges::sort(order, [&](std::size_t a, std::size_t b) {
        const path::PointF pa = layout.regions[a].centroid;
        const path::PointF pb = layout.regions[b].centroid;
        if (pa.y != pb.y) {
            return pa.y < pb.y;
        }
        if (pa.x != pb.x) {
            return pa.x < pb.x;
        }
        return a < b;
    });
    const auto at = std::ranges::find(order, from);
    if (at == order.end()) {
        return order.front();
    }
    if (direction == MapNavDirection::Next) {
        return at + 1 == order.end() ? *at : *(at + 1);
    }
    if (direction == MapNavDirection::Previous) {
        return at == order.begin() ? *at : *(at - 1);
    }
    const path::PointF origin = layout.regions[from].centroid;
    std::size_t best = from;
    double best_score = std::numeric_limits<double>::infinity();
    for (const std::size_t i : order) {
        if (i == from) {
            continue;
        }
        const double dx = static_cast<double>(layout.regions[i].centroid.x) - origin.x;
        const double dy = static_cast<double>(layout.regions[i].centroid.y) - origin.y;
        double along = 0.0;
        double across = 0.0;
        switch (direction) {
        case MapNavDirection::Left:
            along = -dx;
            across = dy;
            break;
        case MapNavDirection::Right:
            along = dx;
            across = dy;
            break;
        case MapNavDirection::Up:
            along = -dy;
            across = dx;
            break;
        case MapNavDirection::Down:
            along = dy;
            across = dx;
            break;
        case MapNavDirection::Next:
        case MapNavDirection::Previous:
            break; // handled above
        }
        if (along <= 0.0) {
            continue;
        }
        const double score = along + 2.0 * std::fabs(across); // favour the straight line
        if (score < best_score) {
            best_score = score;
            best = i;
        }
    }
    return best;
}

std::vector<MapBubble> layout_map_bubbles(const ChoroplethLayout& layout,
                                          const BubbleOptions& options) {
    std::vector<MapBubble> out;
    double vmax = 0.0;
    for (const ChoroplethRegion& r : layout.regions) {
        if (r.visible && r.has_value && r.value > 0.0) {
            vmax = std::max(vmax, r.value);
        }
    }
    if (vmax <= 0.0) {
        return out;
    }
    for (const ChoroplethRegion& r : layout.regions) {
        if (!r.visible || !r.has_value || r.value <= 0.0) {
            continue;
        }
        const double radius = static_cast<double>(options.max_radius) * std::sqrt(r.value / vmax);
        out.push_back({r.region, r.centroid,
                       std::max(options.min_radius, static_cast<float>(radius)), r.value});
    }
    std::ranges::stable_sort(
        out, [](const MapBubble& a, const MapBubble& b) { return a.value > b.value; });
    return out;
}

std::vector<MapTableRow> choropleth_table(const MapGeometry& geometry,
                                          const ChoroplethLayout& layout) {
    std::vector<MapTableRow> rows;
    rows.reserve(geometry.regions.size());
    for (std::size_t i = 0; i < geometry.regions.size() && i < layout.regions.size(); ++i) {
        MapTableRow row{geometry.regions[i].name, geometry.regions[i].key, {}};
        if (layout.regions[i].has_value) {
            char buf[64];
            std::snprintf(buf, sizeof buf, "%.15g", layout.regions[i].value);
            row.value = buf;
        }
        rows.push_back(std::move(row));
    }
    std::ranges::stable_sort(
        rows, [](const MapTableRow& a, const MapTableRow& b) { return a.name < b.name; });
    return rows;
}

} // namespace tessera::ui::chart

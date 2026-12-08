// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_map_geo.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <unordered_set>

namespace tessera::ui::chart {

namespace {

void note(std::vector<MatrixDiagnostic>* out, std::string_view code, std::string where,
          std::string message) {
    if (out != nullptr) {
        out->push_back({code, std::move(where), std::move(message)});
    }
}

std::string lowered(std::string_view s) {
    std::string out(s);
    std::ranges::transform(out, out.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// Lower-case letters and digits only: "Cote d'Ivoire" and "cote divoire" agree.
std::string folded(std::string_view s) {
    std::string out;
    for (const unsigned char c : s) {
        if (std::isalnum(c) != 0) {
            out.push_back(static_cast<char>(std::tolower(c)));
        }
    }
    return out;
}

bool valid_polygon(const MapPolygon& polygon) {
    if (polygon.rings.empty() || polygon.rings.front().size() < 3) {
        return false;
    }
    return std::ranges::all_of(polygon.rings, [](const std::vector<MapLonLat>& ring) {
        return std::ranges::all_of(
            ring, [](const MapLonLat& p) { return std::isfinite(p.lon) && std::isfinite(p.lat); });
    });
}

} // namespace

bool MapGeometryRegistry::register_geometry(MapGeometry geometry,
                                            std::vector<MatrixDiagnostic>* diagnostics) {
    const std::string where = "geometry[" + geometry.id + "]";
    if (geometry.id.empty()) {
        note(diagnostics, kMapGeometry, "geometry.id", "a geometry needs a non-empty id");
        return false;
    }
    if (find(geometry.id) != nullptr) {
        note(diagnostics, kMapGeometry, where, "a geometry with this id is already registered");
        return false;
    }
    if (geometry.attribution.empty()) {
        note(diagnostics, kMapGeometry, where + ".attribution",
             "a geometry pack must state its provenance and attribution");
        return false;
    }
    std::unordered_set<std::string> keys;
    for (std::size_t i = 0; i < geometry.regions.size(); ++i) {
        const MapRegion& r = geometry.regions[i];
        const std::string at = where + ".regions[" + std::to_string(i) + "]";
        if (r.key.empty() || !keys.insert(r.key).second) {
            note(diagnostics, kMapGeometry, at + ".key",
                 "region keys must be non-empty and unique");
            return false;
        }
        if (!std::ranges::all_of(r.polygons, valid_polygon)) {
            note(diagnostics, kMapGeometry, at + ".polygons",
                 "every polygon needs an outer ring of at least three finite points");
            return false;
        }
    }
    geometries_.push_back(std::move(geometry));
    return true;
}

const MapGeometry* MapGeometryRegistry::find(std::string_view id) const noexcept {
    for (const MapGeometry& g : geometries_) {
        if (g.id == id) {
            return &g;
        }
    }
    return nullptr;
}

std::size_t map_region_index(const MapGeometry& geometry, std::string_view key) noexcept {
    for (std::size_t i = 0; i < geometry.regions.size(); ++i) {
        if (geometry.regions[i].key == key) {
            return i;
        }
    }
    return kMatrixNone;
}

std::vector<MapLonLat> map_geometry_points(const MapGeometry& geometry) {
    std::vector<MapLonLat> out;
    for (const MapRegion& r : geometry.regions) {
        for (const MapPolygon& p : r.polygons) {
            if (!p.rings.empty()) {
                out.insert(out.end(), p.rings.front().begin(), p.rings.front().end());
            }
        }
    }
    return out;
}

MapJoin map_join(const MapGeometry& geometry, const std::vector<MapDatum>& data,
                 const MapJoinOptions& options) {
    MapJoin join;
    join.region_of_datum.assign(data.size(), kMatrixNone);
    join.datum_of_region.assign(geometry.regions.size(), kMatrixNone);
    for (std::size_t i = 0; i < data.size(); ++i) {
        const MapDatum& d = data[i];
        const std::string where = "data[" + std::to_string(i) + "]";
        if (!std::isfinite(d.value)) {
            note(&join.diagnostics, kMapValue, where + ".value",
                 "the value is not a finite number");
            continue;
        }
        std::size_t region = map_region_index(geometry, d.key);
        if (region == kMatrixNone && options.fuzzy) {
            const std::string want_key = lowered(d.key);
            const std::string want_name = folded(d.key);
            for (std::size_t r = 0; r < geometry.regions.size() && region == kMatrixNone; ++r) {
                if (lowered(geometry.regions[r].key) == want_key) {
                    region = r;
                }
            }
            for (std::size_t r = 0; r < geometry.regions.size() && region == kMatrixNone; ++r) {
                if (!want_name.empty() && folded(geometry.regions[r].name) == want_name) {
                    region = r;
                }
            }
            if (region != kMatrixNone) {
                note(&join.diagnostics, kMapJoinFuzzy, where + ".key",
                     "\"" + d.key + "\" joined to region \"" + geometry.regions[region].key +
                         "\" by a fuzzy match");
            }
        }
        if (region == kMatrixNone) {
            note(&join.diagnostics, kMapJoinUnmatched, where + ".key",
                 "no region has the key \"" + d.key + "\"");
            continue;
        }
        if (join.datum_of_region[region] != kMatrixNone) {
            note(&join.diagnostics, kMapJoinDuplicate, where + ".key",
                 "region \"" + geometry.regions[region].key +
                     "\" already has a value; the first wins");
            continue;
        }
        join.region_of_datum[i] = region;
        join.datum_of_region[region] = i;
    }
    return join;
}

} // namespace tessera::ui::chart

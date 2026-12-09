// SPDX-License-Identifier: MIT
//
// Geometry packs, the registry and the data join of the map chart family
// (docs/design/chart-map-family.md section 3). A geometry is a set of regions keyed by a stable
// code (ISO-3, state abbreviation, ISO-3166-2); data joins to a region by that key. Packs are
// built into the application, never downloaded, and carry their provenance. Pure and deterministic.

#pragma once

#include "tessera/ui/chart/chart_map_projection.hpp"
#include "tessera/ui/chart/chart_matrix_common.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

inline constexpr std::string_view kMapJoinUnmatched = "TESSERA_CHART_MAP_JOIN_UNMATCHED";
inline constexpr std::string_view kMapJoinDuplicate = "TESSERA_CHART_MAP_JOIN_DUPLICATE";
inline constexpr std::string_view kMapJoinFuzzy = "TESSERA_CHART_MAP_JOIN_FUZZY";
inline constexpr std::string_view kMapValue = "TESSERA_CHART_MAP_VALUE";
inline constexpr std::string_view kMapGeometry = "TESSERA_CHART_MAP_GEOMETRY";
inline constexpr std::string_view kMapDrill = "TESSERA_CHART_MAP_DRILL";

// One polygon: ring 0 is the outer boundary, later rings are holes. Rings are implicitly closed
// (the first point is not repeated).
struct MapPolygon {
    std::vector<std::vector<MapLonLat>> rings;
};

struct MapRegion {
    std::string key;  // join key, unique within the geometry
    std::string name; // display name
    std::vector<MapPolygon> polygons;
    std::string child_geometry; // geometry id a drilldown opens; empty when the region is a leaf
};

struct MapGeometry {
    std::string id;
    std::string attribution; // provenance text; a pack without it is rejected by the registry
    std::vector<MapRegion> regions;
};

// Owns geometries by id. Registration validates: a non-empty id and attribution, unique non-empty
// region keys, polygons with an outer ring of at least three finite points. A rejected geometry
// is not stored and the diagnostics say why.
class MapGeometryRegistry {
public:
    [[nodiscard]] bool register_geometry(MapGeometry geometry,
                                         std::vector<MatrixDiagnostic>* diagnostics = nullptr);
    [[nodiscard]] const MapGeometry* find(std::string_view id) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept {
        return geometries_.size();
    }

private:
    std::vector<MapGeometry> geometries_;
};

// Index of the region with `key` (exact match), or kMatrixNone.
[[nodiscard]] std::size_t map_region_index(const MapGeometry& geometry,
                                           std::string_view key) noexcept;

// Every outer-ring vertex of the geometry, for fitting a projection.
[[nodiscard]] std::vector<MapLonLat> map_geometry_points(const MapGeometry& geometry);

struct MapDatum {
    std::string key;
    double value = 0.0;
};

struct MapJoinOptions {
    // Also match case-insensitively on the key, then on the display name with punctuation and
    // spaces removed. Each fuzzy match gets a kMapJoinFuzzy diagnostic so it is never silent.
    bool fuzzy = false;
};

struct MapJoin {
    std::vector<std::size_t> region_of_datum; // per datum: region index or kMatrixNone
    std::vector<std::size_t> datum_of_region; // per region: datum index or kMatrixNone
    std::vector<MatrixDiagnostic> diagnostics;
};

// Joins data to regions by key. A later datum for an already-joined region is dropped with
// kMapJoinDuplicate (the first wins); an unknown key gives kMapJoinUnmatched; a non-finite value
// gives kMapValue and the datum does not join. Diagnostics never gate the result.
[[nodiscard]] MapJoin map_join(const MapGeometry& geometry, const std::vector<MapDatum>& data,
                               const MapJoinOptions& options = {});

} // namespace tessera::ui::chart

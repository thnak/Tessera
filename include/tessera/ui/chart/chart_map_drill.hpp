// SPDX-License-Identifier: MIT
//
// Drilldown state of the map chart family (docs/design/chart-map-family.md section 7): clicking a
// region opens its child geometry scoped to that region, a breadcrumb records the path, and the
// camera tweens between the two extents. The state is a value type; rendering reads it.

#pragma once

#include "tessera/ui/chart/chart_map_geo.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::chart {

struct MapDrillCrumb {
    std::string geometry_id; // the geometry this crumb shows
    std::string region_key;  // the region of the parent that was opened; empty for the root
    std::string label;       // breadcrumb text: the root's label or the region's name
};

class MapDrillState {
public:
    MapDrillState(std::string root_geometry_id, std::string root_label);

    [[nodiscard]] const std::vector<MapDrillCrumb>& crumbs() const noexcept {
        return crumbs_;
    }
    [[nodiscard]] const std::string& current_geometry() const noexcept {
        return crumbs_.back().geometry_id;
    }
    [[nodiscard]] bool at_root() const noexcept {
        return crumbs_.size() == 1;
    }

    // Opens the child geometry of `region_key` in the current geometry. False (state unchanged,
    // a kMapDrill diagnostic when requested) when the geometry or region is unknown, the region is
    // a leaf, or the child geometry is not registered.
    bool drill(const MapGeometryRegistry& registry, std::string_view region_key,
               std::vector<MatrixDiagnostic>* diagnostics = nullptr);
    // One level up; false at the root.
    bool up();
    // Jumps to breadcrumb `index` (0 is the root), dropping everything below. False out of range.
    bool to_crumb(std::size_t index);

private:
    std::vector<MapDrillCrumb> crumbs_;
};

// Keys the breadcrumb handles: Escape and Backspace go up one level, Home returns to the root.
enum class MapDrillKey : std::uint8_t { Escape, Backspace, Home };
bool map_drill_key(MapDrillState& state, MapDrillKey key);

// The camera extent between two rectangles at progress t (clamped 0..1), eased with smoothstep. A
// zero `duration_ms` (reduced motion) yields the target immediately: use map_zoom_progress.
[[nodiscard]] rendering::rhi::Rect map_zoom_rect(const rendering::rhi::Rect& from,
                                                 const rendering::rhi::Rect& to, double t) noexcept;
// Progress 0..1 after `elapsed_ms`; 1 when the duration is not positive.
[[nodiscard]] double map_zoom_progress(double elapsed_ms, double duration_ms) noexcept;

} // namespace tessera::ui::chart

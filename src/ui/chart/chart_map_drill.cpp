// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_map_drill.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

MapDrillState::MapDrillState(std::string root_geometry_id, std::string root_label) {
    crumbs_.push_back({std::move(root_geometry_id), {}, std::move(root_label)});
}

bool MapDrillState::drill(const MapGeometryRegistry& registry, std::string_view region_key,
                          std::vector<MatrixDiagnostic>* diagnostics) {
    const auto fail = [&](std::string message) {
        if (diagnostics != nullptr) {
            diagnostics->push_back({kMapDrill, "drill", std::move(message)});
        }
        return false;
    };
    const MapGeometry* geometry = registry.find(current_geometry());
    if (geometry == nullptr) {
        return fail("the current geometry is not registered");
    }
    const std::size_t index = map_region_index(*geometry, region_key);
    if (index == kMatrixNone) {
        return fail("the geometry has no region \"" + std::string(region_key) + "\"");
    }
    const MapRegion& region = geometry->regions[index];
    if (region.child_geometry.empty()) {
        return fail("region \"" + region.key + "\" has no child geometry");
    }
    if (registry.find(region.child_geometry) == nullptr) {
        return fail("child geometry \"" + region.child_geometry + "\" is not registered");
    }
    crumbs_.push_back({region.child_geometry, region.key, region.name});
    return true;
}

bool MapDrillState::up() {
    if (at_root()) {
        return false;
    }
    crumbs_.pop_back();
    return true;
}

bool MapDrillState::to_crumb(std::size_t index) {
    if (index >= crumbs_.size()) {
        return false;
    }
    crumbs_.resize(index + 1);
    return true;
}

bool map_drill_key(MapDrillState& state, MapDrillKey key) {
    switch (key) {
    case MapDrillKey::Escape:
    case MapDrillKey::Backspace:
        return state.up();
    case MapDrillKey::Home:
        return !state.at_root() && state.to_crumb(0);
    }
    return false;
}

rendering::rhi::Rect map_zoom_rect(const rendering::rhi::Rect& from, const rendering::rhi::Rect& to,
                                   double t) noexcept {
    const double c = std::isfinite(t) ? std::clamp(t, 0.0, 1.0) : 1.0;
    const double e = c * c * (3.0 - 2.0 * c);
    const auto mix = [e](float a, float b) {
        return static_cast<float>(static_cast<double>(a) + (static_cast<double>(b) - a) * e);
    };
    return {mix(from.x, to.x), mix(from.y, to.y), mix(from.width, to.width),
            mix(from.height, to.height)};
}

double map_zoom_progress(double elapsed_ms, double duration_ms) noexcept {
    if (!(duration_ms > 0.0) || !std::isfinite(elapsed_ms)) {
        return 1.0;
    }
    return std::clamp(elapsed_ms / duration_ms, 0.0, 1.0);
}

} // namespace tessera::ui::chart

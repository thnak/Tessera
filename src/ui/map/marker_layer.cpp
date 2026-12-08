// SPDX-License-Identifier: MIT

#include "tessera/ui/map/marker_layer.hpp"

#include <algorithm>
#include <utility>

namespace tessera::ui::map {

bool MarkerLayer::add(Marker marker) {
    if (markers_.size() >= kMaxMarkers || find(marker.id) != nullptr) {
        return false;
    }
    markers_.push_back(std::move(marker));
    return true;
}

bool MarkerLayer::move(std::uint32_t id, LatLng position) {
    const auto index = index_of(id);
    if (!index) {
        return false;
    }
    markers_[*index].position = position;
    return true;
}

bool MarkerLayer::remove(std::uint32_t id) {
    const auto index = index_of(id);
    if (!index) {
        return false;
    }
    markers_.erase(markers_.begin() + static_cast<std::ptrdiff_t>(*index));
    return true;
}

const Marker* MarkerLayer::find(std::uint32_t id) const noexcept {
    const auto index = index_of(id);
    return index ? &markers_[*index] : nullptr;
}

std::optional<std::size_t> MarkerLayer::index_of(std::uint32_t id) const noexcept {
    for (std::size_t i = 0; i < markers_.size(); ++i) {
        if (markers_[i].id == id) {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<std::uint32_t> MarkerLayer::hit_test(const MapViewport& view, ScreenPoint p,
                                                   double slop) const noexcept {
    for (std::size_t i = markers_.size(); i-- > 0;) {
        const Marker& m = markers_[i];
        const ScreenPoint s = view.to_screen(m.position);
        const double r = static_cast<double>(m.radius) + slop;
        const double dx = p.x - s.x;
        const double dy = p.y - s.y;
        if (dx * dx + dy * dy <= r * r) {
            return m.id;
        }
    }
    return std::nullopt;
}

} // namespace tessera::ui::map

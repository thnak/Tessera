// SPDX-License-Identifier: MIT

// The marker overlay layer (docs/design/map-component.md section 7): bounded list of labelled
// points with stable ids, drawn above the tiles and hit-tested for pointer and keyboard use.

#pragma once

#include "tessera/ui/map/map_viewport.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tessera::ui::map {

struct MapColor {
    std::uint8_t r = 0, g = 0, b = 0, a = 255;
};

struct Marker {
    std::uint32_t id = 0;
    LatLng position;
    std::string label; // spoken by assistive technology, so give every marker one
    MapColor color{214, 40, 57, 255};
    std::uint8_t radius = 8; // pixels
};

class MarkerLayer {
public:
    static constexpr std::size_t kMaxMarkers = 4096;

    // False for a duplicate id or a full layer.
    bool add(Marker marker);
    // Replaces the position of an existing marker; false for an unknown id.
    bool move(std::uint32_t id, LatLng position);
    bool remove(std::uint32_t id);
    void clear() noexcept {
        markers_.clear();
    }

    [[nodiscard]] std::span<const Marker> markers() const noexcept {
        return markers_;
    }
    [[nodiscard]] const Marker* find(std::uint32_t id) const noexcept;
    [[nodiscard]] std::optional<std::size_t> index_of(std::uint32_t id) const noexcept;
    // The topmost (last added) marker whose disc, grown by `slop` pixels, contains the point.
    [[nodiscard]] std::optional<std::uint32_t> hit_test(const MapViewport& view, ScreenPoint p,
                                                        double slop = 4.0) const noexcept;

private:
    std::vector<Marker> markers_;
};

} // namespace tessera::ui::map

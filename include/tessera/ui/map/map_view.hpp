// SPDX-License-Identifier: MIT

// MapView (docs/design/map-component.md sections 5 to 9): the engine side of the Map component. It
// owns the viewport, the tile cache, the loader and the marker layer, turns pointer, wheel, pinch
// and key input into view changes, animates zoom (instantly under reduced motion), and composes
// the picture on demand. It is host-agnostic: the owner feeds plain coordinates and keys, calls
// advance() each frame while animating(), and renders and presents only while needs_redraw() is
// true, so a settled map with every tile loaded schedules nothing and presents nothing.

#pragma once

#include "tessera/runtime/async.hpp"
#include "tessera/ui/map/map_raster.hpp"
#include "tessera/ui/map/tile_loader.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::map {

enum class MapKey : std::uint8_t {
    PanLeft,
    PanRight,
    PanUp,
    PanDown,
    ZoomIn,
    ZoomOut,
    Reset,
    NextMarker,
    PreviousMarker,
    ActivateMarker,
};

// What the binding exposes to assistive technology (docs/design/map-component.md section 10).
struct MapAccessibility {
    std::string role = "application";
    std::string role_description = "map";
    std::string label;
    std::string value; // zoom, centre, marker count, loading state
    std::string live;  // last keyboard-driven announcement; empty until one happens
    std::size_t marker_count = 0;
    bool loading = false;
};

class MapView {
public:
    struct Config {
        MapViewport viewport;
        std::string label = "Map";
        bool reduced_motion = false;
        MapStyle style;
        std::size_t cache_bytes = 32U * 1024U * 1024U;
        TileLoader::Config loader;
        double zoom_animation_ms = 160.0;
        double wheel_zoom_per_notch = 0.25;
        double key_pan_pixels = 64.0;
    };

    MapView(TileSource source, TileFetcher fetcher, runtime::CompletionQueue& completions,
            Config config);

    // View state. Programmatic changes are instant and clamped.
    [[nodiscard]] const MapViewport& viewport() const noexcept {
        return view_;
    }
    void set_view(LatLng center, double zoom);
    void fit_bounds(LatLng south_west, LatLng north_east, double padding = 24.0);
    void resize(double width, double height);
    void set_reduced_motion(bool reduced);

    // Markers; a change schedules a redraw.
    bool add_marker(Marker marker);
    bool move_marker(std::uint32_t id, LatLng position);
    bool remove_marker(std::uint32_t id);
    [[nodiscard]] const MarkerLayer& markers() const noexcept {
        return markers_;
    }
    void set_on_marker_activated(std::function<void(std::uint32_t)> callback) {
        on_marker_activated_ = std::move(callback);
    }

    // Pointer, wheel (notches > 0 zoom in), pinch (scale is cumulative since pinch_begin) and keys.
    void pointer_down(ScreenPoint p);
    void pointer_move(ScreenPoint p);
    void pointer_up(ScreenPoint p);
    void pointer_cancel();
    [[nodiscard]] bool dragging() const noexcept {
        return drag_active_;
    }
    void wheel(ScreenPoint anchor, double notches);
    void pinch_begin();
    void pinch_update(double scale, ScreenPoint focal);
    void pinch_end();
    // True when the key was used.
    bool key(MapKey key);

    // Frame protocol.
    bool advance(double dt_ms);
    [[nodiscard]] bool animating() const noexcept {
        return zoom_anim_.active;
    }
    // Asks the loader for the tiles of the current view (a no-op when that list is unchanged).
    void sync_tiles();
    [[nodiscard]] bool needs_redraw() const noexcept {
        return redraw_;
    }
    // Draws and clears the redraw flag.
    RasterStats render(MapImage& image);

    [[nodiscard]] MapAccessibility accessibility() const;
    [[nodiscard]] const TileSource& source() const noexcept {
        return loader_.source();
    }
    [[nodiscard]] TileCache& cache() noexcept {
        return cache_;
    }
    [[nodiscard]] TileLoader& loader() noexcept {
        return loader_;
    }
    [[nodiscard]] std::optional<std::uint32_t> focused_marker() const noexcept {
        return focused_;
    }

private:
    struct ZoomAnimation {
        bool active = false;
        double from = 0.0, to = 0.0, elapsed_ms = 0.0;
        ScreenPoint anchor;
    };

    void zoom_to(double target, ScreenPoint anchor);
    void changed();
    void focus_marker(std::size_t index);
    void announce(std::string text);

    MapViewport view_;
    MapViewport initial_;
    Config config_;
    TileCache cache_;
    TileLoader loader_;
    MarkerLayer markers_;
    std::function<void(std::uint32_t)> on_marker_activated_;
    ZoomAnimation zoom_anim_;
    std::vector<TileId> last_wanted_;
    std::vector<VisibleTile> plan_;
    std::optional<std::uint32_t> focused_;
    std::string live_;
    bool redraw_ = true;
    bool drag_active_ = false;
    bool pointer_down_ = false;
    ScreenPoint down_at_;
    ScreenPoint last_;
    double pinch_start_zoom_ = 0.0;
};

} // namespace tessera::ui::map

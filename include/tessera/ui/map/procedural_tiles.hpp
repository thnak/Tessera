// SPDX-License-Identifier: MIT

// Deterministic procedural tiles (docs/design/map-component.md section 3): the offline TileSource
// the tests, goldens and gallery use. A tile is a smooth world-space gradient (so neighbours and
// zoom levels line up visibly), a checker, a border and its "z/x/y" label in a built-in digit font.
// No file, no network, no clock, no randomness.

#pragma once

#include "tessera/runtime/async.hpp"
#include "tessera/ui/map/tile_source.hpp"

#include <functional>

namespace tessera::ui::map {

struct ProceduralOptions {
    // When set, rendering is deferred to this executor, which a test runs by hand (the stand-in for
    // a network round trip). Null completes inline.
    runtime::ManualExecutor* executor = nullptr;
    // Tiles for which this returns true complete with Failed.
    std::function<bool(TileId)> fail;
};

[[nodiscard]] TileSource procedural_source(int tile_size = 256);
[[nodiscard]] TilePixels render_procedural_tile(TileId id, int tile_size = 256);
[[nodiscard]] TileFetcher procedural_fetcher(ProceduralOptions options = {});

} // namespace tessera::ui::map

// SPDX-License-Identifier: MIT

// The tile source seam (docs/design/map-component.md section 3). Tessera bundles no tiles and makes
// no network call: a TileSource describes where tiles live (URL template, credit line, zoom range)
// and a user-supplied TileFetcher turns a request into decoded pixels however the app likes (its
// HTTP stack plus an image decoder, a bundled mbtiles reader, a test double).

#pragma once

#include "tessera/runtime/async.hpp"
#include "tessera/ui/map/tile_math.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace tessera::ui::map {

struct TileSource {
    // Placeholders: {z} {x} {y} and optionally {s} (a subdomain from `subdomains`, chosen by
    // (x + y) % count so the same tile always asks the same host).
    std::string url_template;
    std::vector<std::string> subdomains;
    // The credit line the map MUST show (most providers' terms require it). Required, non-empty.
    std::string attribution;
    int min_zoom = 0;
    int max_zoom = 19;
    int tile_size = 256;

    // Empty string when usable, else the reason (missing placeholder, empty attribution, bad
    // range).
    [[nodiscard]] std::string validate() const;
    // The URL of `id`; the column is already wrapped by the caller.
    [[nodiscard]] std::string expand(TileId id) const;
};

// Decoded RGBA8 pixels, rows top to bottom, `size` x `size`.
struct TilePixels {
    int size = 0;
    std::vector<std::uint8_t> rgba;
    [[nodiscard]] bool valid_for(int tile_size) const noexcept {
        return size == tile_size && tile_size > 0 &&
               rgba.size() == static_cast<std::size_t>(tile_size) * tile_size * 4U;
    }
};

struct TileRequest {
    TileId id;
    std::string url;
    int tile_size = 256;
};

enum class TileFetchStatus : std::uint8_t { Ok, Failed, Cancelled };

struct TileFetchResult {
    TileFetchStatus status = TileFetchStatus::Failed;
    TilePixels pixels;
};

// Called exactly once per request, from ANY thread (inline inside the fetcher is fine). The loader
// marshals it onto the UI thread; a late call after cancellation is ignored.
using TileFetchDone = std::function<void(TileFetchResult)>;

// Starts a fetch and returns promptly (it runs on the UI thread and must never block on I/O). The
// token is cancelled when the tile is no longer wanted; the fetcher should abandon the work, and
// may still call `done` (the result is then discarded).
using TileFetcher =
    std::function<void(const TileRequest&, runtime::CancellationToken, TileFetchDone)>;

} // namespace tessera::ui::map

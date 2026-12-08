// SPDX-License-Identifier: MIT

// Bounded LRU cache of decoded tiles (docs/design/map-component.md section 4). The budget is in
// bytes of pixel data, so a 512 px source costs four times a 256 px one; inserting evicts the
// least recently used tiles until the new one fits. UI thread only.

#pragma once

#include "tessera/ui/map/tile_math.hpp"
#include "tessera/ui/map/tile_source.hpp"

#include <cstddef>
#include <cstdint>
#include <list>
#include <unordered_map>

namespace tessera::ui::map {

class TileCache {
public:
    struct Stats {
        std::uint64_t hits = 0;
        std::uint64_t misses = 0;
        std::uint64_t inserts = 0;
        std::uint64_t evictions = 0;
        std::uint64_t rejected = 0;
    };

    explicit TileCache(std::size_t max_bytes = 32U * 1024U * 1024U)
        : max_bytes_(max_bytes) {}

    // Marks the tile most recently used. The pointer stays valid until the next put() or clear().
    [[nodiscard]] const TilePixels* get(TileId id);
    // Same lookup without touching recency or the counters (planning, tests).
    [[nodiscard]] const TilePixels* peek(TileId id) const;
    [[nodiscard]] bool contains(TileId id) const {
        return peek(id) != nullptr;
    }
    // False (and counted) when one tile alone exceeds the budget. Replaces an existing entry.
    bool put(TileId id, TilePixels pixels);
    void clear();

    [[nodiscard]] std::size_t tile_count() const noexcept {
        return order_.size();
    }
    [[nodiscard]] std::size_t bytes() const noexcept {
        return bytes_;
    }
    [[nodiscard]] std::size_t max_bytes() const noexcept {
        return max_bytes_;
    }
    [[nodiscard]] const Stats& stats() const noexcept {
        return stats_;
    }

private:
    struct Entry {
        std::uint64_t key;
        TilePixels pixels;
    };
    void evict_to_fit(std::size_t incoming);

    std::size_t max_bytes_;
    std::size_t bytes_ = 0;
    std::list<Entry> order_; // front = most recent
    std::unordered_map<std::uint64_t, std::list<Entry>::iterator> index_;
    Stats stats_;
};

} // namespace tessera::ui::map

// SPDX-License-Identifier: MIT

#include "tessera/ui/map/tile_cache.hpp"

#include <utility>

namespace tessera::ui::map {

const TilePixels* TileCache::get(TileId id) {
    const auto it = index_.find(tile_key(id));
    if (it == index_.end()) {
        ++stats_.misses;
        return nullptr;
    }
    ++stats_.hits;
    order_.splice(order_.begin(), order_, it->second);
    return &it->second->pixels;
}

const TilePixels* TileCache::peek(TileId id) const {
    const auto it = index_.find(tile_key(id));
    return it == index_.end() ? nullptr : &it->second->pixels;
}

bool TileCache::put(TileId id, TilePixels pixels) {
    const std::size_t cost = pixels.rgba.size();
    const std::uint64_t key = tile_key(id);
    if (const auto it = index_.find(key); it != index_.end()) {
        bytes_ -= it->second->pixels.rgba.size();
        order_.erase(it->second);
        index_.erase(it);
    }
    if (cost > max_bytes_) {
        ++stats_.rejected;
        return false;
    }
    evict_to_fit(cost);
    order_.push_front(Entry{key, std::move(pixels)});
    index_[key] = order_.begin();
    bytes_ += cost;
    ++stats_.inserts;
    return true;
}

void TileCache::evict_to_fit(std::size_t incoming) {
    while (!order_.empty() && bytes_ + incoming > max_bytes_) {
        const Entry& victim = order_.back();
        bytes_ -= victim.pixels.rgba.size();
        index_.erase(victim.key);
        order_.pop_back();
        ++stats_.evictions;
    }
}

void TileCache::clear() {
    order_.clear();
    index_.clear();
    bytes_ = 0;
}

} // namespace tessera::ui::map

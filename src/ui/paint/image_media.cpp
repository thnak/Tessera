// SPDX-License-Identifier: MIT

// See image_media.hpp. The cache mirrors `BackgroundLayerCache` (background_layer_cache.cpp) so
// both have the same LRU, determinism and byte-accounting rules; only the key and the value differ.

#include "tessera/ui/paint/image_media.hpp"
#include "tessera/ui/style/text/text_readers.hpp"

#include <utility>

namespace tessera::ui::paint {

std::size_t ImageMediaQueryCache::entry_bytes(std::size_t text_size, const Value& value) {
    // The key is copied into the map; the value is the parsed list. `MediaQueryList` owns one
    // vector of queries, each of which owns a type string, a condition vector and, per condition,
    // two value strings. The estimate is generous on purpose: the bound only has to keep an app
    // with a few dozen distinct queries well inside it.
    std::size_t bytes = text_size + sizeof(Value) + 64;
    for (const style::MediaQuery& query : value.list.queries) {
        bytes += query.type.size() + 64;
        for (const style::MediaCondition& condition : query.conditions) {
            bytes += condition.value.size() + condition.upper_value.size() + 48;
        }
    }
    return bytes;
}

ImageMediaQueryCache::ImageMediaQueryCache(ImageMediaQueryCacheConfig config)
    : config_(config) {}

const ImageMediaQueryCache::Value& ImageMediaQueryCache::get(std::string_view text) {
    if (!enabled()) {
        style::MediaQueryParseResult parsed = style::media_query_list_from_text(text);
        scratch_ = Value{};
        scratch_.ok = parsed.ok;
        if (parsed.ok) {
            scratch_.list = std::move(parsed.list);
        }
        return scratch_;
    }
    const auto found = entries_.find(text);
    if (found != entries_.end()) {
        ++counters_.hits;
        lru_.splice(lru_.begin(), lru_, found->second.lru);
        return found->second.value;
    }
    ++counters_.misses;
    style::MediaQueryParseResult parsed = style::media_query_list_from_text(text);
    Value value;
    value.ok = parsed.ok;
    if (parsed.ok) {
        value.list = std::move(parsed.list);
    }
    const std::size_t bytes = entry_bytes(text.size(), value);
    while (!entries_.empty() &&
           (entries_.size() >= config_.max_entries || bytes_ + bytes > config_.max_bytes)) {
        evict_one();
    }
    std::string key;
    key.assign(text);
    const auto position = entries_.try_emplace(std::move(key), Entry{}).first;
    Entry& entry = position->second;
    entry.value = std::move(value);
    entry.bytes = bytes;
    lru_.push_front(position->first);
    entry.lru = lru_.begin();
    bytes_ += bytes;
    counters_.entries = entries_.size();
    counters_.bytes = bytes_;
    return entry.value;
}

void ImageMediaQueryCache::evict_one() {
    if (lru_.empty()) {
        return;
    }
    const auto found = entries_.find(lru_.back());
    if (found == entries_.end()) {
        lru_.pop_back();
        return;
    }
    bytes_ -= found->second.bytes;
    lru_.pop_back();
    entries_.erase(found);
}

void ImageMediaQueryCache::invalidate() {
    ++counters_.invalidations;
    clear();
}

void ImageMediaQueryCache::clear() {
    entries_.clear();
    lru_.clear();
    bytes_ = 0;
    counters_.entries = 0;
    counters_.bytes = 0;
}

void ImageMediaQueryCache::set_enabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled_) {
        clear();
    }
}

ImageMediaQueryCacheStats ImageMediaQueryCache::stats() const {
    ImageMediaQueryCacheStats result = counters_;
    result.entries = entries_.size();
    result.bytes = bytes_;
    return result;
}

} // namespace tessera::ui::paint

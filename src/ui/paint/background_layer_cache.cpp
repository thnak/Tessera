// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/value_codec.hpp"
#include "tessera/ui/paint/background_layer_cache.hpp"
#include "tessera/ui/perf_counters.hpp"

#include <string_view>
#include <utility>
#include <variant>

namespace tessera::ui::paint {
namespace {

constexpr std::size_t kLruNodePointers = 2 * sizeof(void*);

} // namespace

BackgroundLayerCache::BackgroundLayerCache(BackgroundLayerCacheConfig config)
    : config_(config) {}

std::size_t BackgroundLayerCache::entry_bytes(std::size_t text_size) {
    // The entry, its LRU node, and the key text it owns. The parsed value is inside the entry.
    return sizeof(Entry) + kLruNodePointers + sizeof(std::string) + text_size;
}

const BackgroundLayerCache::Value& BackgroundLayerCache::get(std::string_view text) {
    const bool cacheable = enabled();

    if (cacheable) {
        const auto found = entries_.find(text);
        if (found != entries_.end()) {
            ++counters_.hits;
            perf::bump(perf::Counter::BgLayerHit);
            // Splice only moves the existing list node; a hit allocates nothing.
            lru_.splice(lru_.begin(), lru_, found->second.lru);
            return found->second.value;
        }
    }

    ++counters_.misses;
    perf::bump(perf::Counter::BgLayerMiss);
    Value value;
    if (const auto aggregate =
            style::aggregate_value_from_text(style::AggregateKind::BackgroundLayers, text)) {
        if (const auto* layers = std::get_if<style::BackgroundLayerList>(&*aggregate)) {
            value.parsed = *layers;
        }
    }
    if (!cacheable) {
        scratch_ = std::move(value);
        return scratch_;
    }

    const std::size_t bytes = entry_bytes(text.size());
    if (bytes > config_.max_bytes) {
        // The entry alone exceeds the byte budget: answer through scratch instead of breaking the
        // configured bound.
        scratch_ = std::move(value);
        return scratch_;
    }

    std::string key;
    key.assign(text);
    auto [inserted, ok] = entries_.try_emplace(std::move(key), Entry{});
    (void)ok;
    inserted->second.value = std::move(value);
    inserted->second.bytes = bytes;
    inserted->second.lru = lru_.insert(lru_.begin(), std::string_view(inserted->first));
    bytes_ += bytes;
    while ((entries_.size() > config_.max_entries || bytes_ > config_.max_bytes) &&
           lru_.size() > 1) {
        evict_one();
    }
    return inserted->second.value;
}

void BackgroundLayerCache::evict_one() {
    if (lru_.empty()) {
        return;
    }
    const auto found = entries_.find(lru_.back());
    if (found != entries_.end()) {
        bytes_ -= found->second.bytes;
        entries_.erase(found); // the view in lru_ dies with it: pop right after
        ++counters_.evictions;
        perf::bump(perf::Counter::BgLayerEvict);
    }
    lru_.pop_back();
}

void BackgroundLayerCache::invalidate() {
    clear();
    ++counters_.invalidations;
}

void BackgroundLayerCache::clear() {
    entries_.clear();
    lru_.clear();
    bytes_ = 0;
    scratch_ = Value{};
}

void BackgroundLayerCache::set_enabled(bool enabled) {
    enabled_ = enabled;
}

BackgroundLayerCacheStats BackgroundLayerCache::stats() const {
    BackgroundLayerCacheStats result = counters_;
    result.entries = entries_.size();
    result.bytes = bytes_;
    return result;
}

} // namespace tessera::ui::paint

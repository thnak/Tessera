// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace tessera::ui::paint {

struct BackgroundLayerCacheConfig {
    // Both budgets are enforced; the newest entry is always kept when it fits. Entries are evicted
    // least-recently-used first, in the same order on every run. One entry is dominated by the
    // cached `BackgroundLayerList` (1672 bytes, issue #731), so 64 entries of distinct values fit
    // the 256 KiB budget; entries are per distinct value, not per node.
    std::size_t max_entries = 64;
    std::size_t max_bytes = 256 * 1024;
};

struct BackgroundLayerCacheStats {
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::uint64_t evictions = 0;
    std::uint64_t invalidations = 0;
    std::size_t entries = 0;
    std::size_t bytes = 0;
};

// Caller-owned bounded LRU of parsed `background-image` layer lists (issue #733 item 2).
//
// Why it exists: `paint_gradient` is reached once per painted node per frame, and for a stylesheet
// value it called `style::parse_background_layers(*style.find("background-image"))`. That is a full
// re-parse of the authored text -- a `split_commas` vector and a `lower(part)` string per layer --
// on every frame for every node with a `background-image`, and the result was thrown away when the
// call returned. The paint cache does not save it: a hit replays recorded ops and never reaches
// `paint_gradient`, so only a *miss* pays the parse, but the first frame, every dirty node and
// every PaintView pay it in full.
//
// The key is the authored value text. It was the style's identity first (the shared-entries block),
// and that was wrong for the shape the cost has: a restyle gives every node its own entries block,
// so a list of 3,000 rows holding 4 distinct gradients needed ~550 entries, the 64-entry bound
// evicted on every miss, and a scan over more nodes than the bound hit 0% (ADR-087 follow-up,
// guibench: miss == evict ~549 per frame). Keyed by text, the number of entries is the number of
// *distinct values*, which is small whatever the node count, and a node that mutates its value
// simply looks up other text, so a cached parse can never describe later text.
//
// The cost of the key is one hash of the value (tens of bytes) per lookup, against a parse that
// allocates; the lookup takes a `string_view` and copies the text only when it inserts.
//
// A `nullopt` from the parser is cached too -- an invalid value is the most expensive case to
// re-parse and the most stable, and a caller paints nothing either way.
class BackgroundLayerCache {
public:
    // The resolved answer for one value: either the layer list, or "this value does not parse".
    // `parsed` mirrors `style::parse_background_layers`' own `std::optional` contract, so a caller
    // cannot tell a cached invalid value from a fresh one.
    struct Value {
        std::optional<style::BackgroundLayerList> parsed;
    };

    explicit BackgroundLayerCache(BackgroundLayerCacheConfig config = {});

    BackgroundLayerCache(const BackgroundLayerCache&) = delete;
    BackgroundLayerCache& operator=(const BackgroundLayerCache&) = delete;

    // The parsed value of `text` (a `background-image` the caller already looked up), parsing and
    // caching it on a miss. The reference is valid until the next `get`, `clear` or `invalidate`.
    const Value& get(std::string_view text);

    void invalidate();
    void clear();
    void set_enabled(bool enabled);
    [[nodiscard]] bool enabled() const {
        return config_.max_entries > 0 && config_.max_bytes > 0 && enabled_;
    }

    [[nodiscard]] BackgroundLayerCacheStats stats() const;

private:
    // Lookups by `string_view` without building a `std::string`.
    struct TextHash {
        using is_transparent = void;
        std::size_t operator()(std::string_view text) const noexcept {
            return std::hash<std::string_view>{}(text);
        }
    };
    struct TextEqual {
        using is_transparent = void;
        bool operator()(std::string_view a, std::string_view b) const noexcept {
            return a == b;
        }
    };

    struct Entry {
        Value value;
        std::size_t bytes = 0;
        // Views the map's own key string, which a node-based map never moves.
        std::list<std::string_view>::iterator lru;
    };

    static std::size_t entry_bytes(std::size_t text_size);
    void evict_one();

    BackgroundLayerCacheConfig config_;
    std::unordered_map<std::string, Entry, TextHash, TextEqual> entries_;
    // Most recently used at the front. Holds the same keys as `entries_`, so the LRU order is
    // deterministic and independent of the unordered_map's bucket layout.
    std::list<std::string_view> lru_;
    std::size_t bytes_ = 0;
    bool enabled_ = true;
    Value scratch_;
    BackgroundLayerCacheStats counters_;
};

} // namespace tessera::ui::paint

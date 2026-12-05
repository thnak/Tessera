// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/image_source.hpp"
#include "tessera/ui/style/media_query.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <list>
#include <string>
#include <string_view>
#include <unordered_map>

namespace tessera::ui::paint {

// Resolves `<source media="...">` queries on an `Image`'s candidate list (#1299 decision 4, "the
// chosen candidate still goes through decode at display size... a change (resize, theme, DPR)
// re-selects"). `ImageSourceCandidate::media` is the authored query text and `media_matches` is the
// answer; this is the one place the query is parsed and evaluated, against the stylesheet engine's
// `MediaContext`, so CSS `@media` and image source selection agree on breakpoints.
//
// **Why a cache and not a memo on the payload.** Paint runs once per node per frame, and the
// authored query text of a candidate is stable across frames while the `MediaContext` changes only
// on a resize, a theme switch or a DPR change. Keyed by the query text, the number of entries is
// the number of distinct queries in the app, so one list shared by 3,000 rows is parsed once, not
// 3,000 times per frame. The cache stores the parsed list (not the answer) because the answer
// changes with the context; a hit is a binary search of media features, not a re-parse.
//
// The cache is caller-owned like `BackgroundLayerCache`: the paint pass holds it on `PaintContext`
// and the host owns the instance, so its lifetime and budget are explicit and it allocates off the
// frame path only on a cache miss.
struct ImageMediaQueryCacheConfig {
    // An entry holds one `MediaQueryList` (a type string and a small condition vector) plus the
    // key. 64 entries of distinct `media` values fit the 64 KiB budget; a real app has a handful.
    std::size_t max_entries = 64;
    std::size_t max_bytes = 64 * 1024;
};

struct ImageMediaQueryCacheStats {
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::uint64_t invalidations = 0;
    std::size_t entries = 0;
    std::size_t bytes = 0;
};

class ImageMediaQueryCache {
public:
    // The resolved answer for one query text: whether it parses, and (only if it does) the parsed
    // list the paint pass evaluates against the current context. `parsed` mirrors
    // `parse_media_query_list`'s `ok` flag, so an invalid query is cached too -- it is the most
    // expensive to re-parse and the most stable.
    struct Value {
        bool ok = false;
        style::MediaQueryList list;
    };

    explicit ImageMediaQueryCache(ImageMediaQueryCacheConfig config = {});

    ImageMediaQueryCache(const ImageMediaQueryCache&) = delete;
    ImageMediaQueryCache& operator=(const ImageMediaQueryCache&) = delete;

    // The parsed form of `text` (an authored `media` value), parsing and caching it on a miss. The
    // reference is valid until the next `get`, `clear` or `invalidate`.
    const Value& get(std::string_view text);

    void invalidate();
    void clear();
    void set_enabled(bool enabled);
    [[nodiscard]] bool enabled() const {
        return config_.max_entries > 0 && config_.max_bytes > 0 && enabled_;
    }

    [[nodiscard]] ImageMediaQueryCacheStats stats() const;

private:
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
        std::list<std::string_view>::iterator lru;
    };

    static std::size_t entry_bytes(std::size_t text_size, const Value& value);
    void evict_one();

    ImageMediaQueryCacheConfig config_;
    std::unordered_map<std::string, Entry, TextHash, TextEqual> entries_;
    std::list<std::string_view> lru_;
    std::size_t bytes_ = 0;
    bool enabled_ = true;
    Value scratch_;
    ImageMediaQueryCacheStats counters_;
};

// Evaluates one candidate's `media` query against `context` and sets its `media_matches`. A
// candidate with an empty `media` matches (nothing to evaluate); a candidate whose query does not
// parse does not match, and is counted in `invalid` so the caller can report a diagnostic once
// instead of painting a blank. `cache` may be null, in which case the query is parsed per call.
//
// The answer is written in place: the caller owns the candidate storage and the parse result is a
// read of the cache, so no string outlives the call. `MediaContext` is passed by const reference
// and is the same snapshot the stylesheet resolved against (the host routes both through one
// writer), so a `@media` breakpoint and a source breakpoint fire together.
inline void resolve_image_source_media(ImageSourceCandidate& candidate, ImageMediaQueryCache* cache,
                                       const style::MediaContext& context, bool& invalid) {
    if (candidate.media.empty()) {
        candidate.media_matches = true;
        return;
    }
    if (cache == nullptr) {
        const style::MediaQueryParseResult parsed = style::parse_media_query_list(candidate.media);
        if (parsed.ok) {
            candidate.media_matches = style::evaluate(parsed.list, context);
        } else {
            candidate.media_matches = false;
            invalid = true;
        }
        return;
    }
    const ImageMediaQueryCache::Value& value = cache->get(candidate.media);
    if (value.ok) {
        candidate.media_matches = style::evaluate(value.list, context);
    } else {
        candidate.media_matches = false;
        invalid = true;
    }
}

// Resolves every candidate of a list in place and returns the number that match (a candidate with
// an empty `media` counts as matching). `invalid` is set when any query failed to parse.
inline std::size_t resolve_image_sources_media(ImageSourceCandidate* candidates, std::size_t count,
                                               ImageMediaQueryCache* cache,
                                               const style::MediaContext& context, bool& invalid) {
    std::size_t matching = 0;
    for (std::size_t index = 0; index < count; ++index) {
        resolve_image_source_media(candidates[index], cache, context, invalid);
        if (candidates[index].media_matches && !candidates[index].src.empty()) {
            ++matching;
        }
    }
    return matching;
}

// A deterministic fingerprint of the `MediaContext` fields an image `<source media>` query can
// read: viewport width/height, resolution, colour scheme and reduced motion. It is the paint
// cache's signal that a record's selected candidate was chosen under another snapshot, so a resize,
// a theme switch or a DPR change misses instead of replaying the wide source at a narrow window.
// The fields a source query cannot read (hover, pointer, posture, backdrop) are left out on
// purpose: a change to them must not invalidate every image record.
[[nodiscard]] inline std::uint64_t image_media_fingerprint(const style::MediaContext& context) {
    const auto roll = [](std::uint64_t state, std::uint64_t value) {
        state ^= value;
        return state * 1099511628211ull;
    };
    const auto bits = [](double value) {
        std::uint64_t bits = 0;
        static_assert(sizeof bits == sizeof value);
        std::memcpy(&bits, &value, sizeof bits);
        return bits;
    };
    std::uint64_t hash = 1469598103934665603ull;
    hash = roll(hash, bits(context.viewport_width));
    hash = roll(hash, bits(context.viewport_height));
    hash = roll(hash, bits(context.resolution_dpi));
    hash = roll(hash, static_cast<std::uint64_t>(context.color_scheme));
    hash = roll(hash, context.prefers_reduced_motion ? 1u : 0u);
    return hash;
}

} // namespace tessera::ui::paint

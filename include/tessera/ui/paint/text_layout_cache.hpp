// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/text/text_feature_runs.hpp"
#include "tessera/ui/text/text_layout.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <list>
#include <map>
#include <string>
#include <string_view>

namespace tessera::ui::paint {

struct TextLayoutCacheConfig {
    // Both budgets are enforced; the newest entry is always kept when it fits. Entries are evicted
    // least-recently-used first. Exact byte accounting (text_layout_cache.cpp):
    // sizeof(Entry) + 2 * (sizeof(Key) + text.capacity()) [map key + LRU key] + 2 pointers
    // (LRU node) + lines.capacity() * sizeof(text::TextLine).
    std::size_t max_entries = 64;
    std::size_t max_bytes = 256 * 1024;
};

struct TextLayoutCacheStats {
    std::uint64_t hits = 0;
    std::uint64_t misses = 0;
    std::uint64_t evictions = 0;
    std::uint64_t invalidations = 0;
    std::size_t entries = 0;
    std::size_t bytes = 0;
};

// Caller-owned bounded LRU cache for wrapped paint text line boxes. Deterministic key: text bytes,
// content-box wrap width, font size/weight/italic/letter-spacing/word-spacing/line-height, wrap
// mode, the `white-space` mode (it changes collapsing and break-spaces units), the `text-transform`
// mapping (it changes the measured glyphs), the whole-run and per-span OpenType feature ids and the
// inline size runs, max_lines, and the metrics-source id. Float key fields
// are compared with exact IEEE equality (no epsilon).
//
// A returned reference is stable until the next call that inserts or evicts (or invalidate/clear):
// a hit performs no allocation and only refreshes the LRU position. There is no global singleton;
// the paint frame/sink owns one instance and passes it through PaintContext. `set_enabled(false)`
// bypasses the cache (miss-only scratch path) for tests/benchmarks.
class TextLayoutCache {
public:
    explicit TextLayoutCache(TextLayoutCacheConfig config = {});

    TextLayoutCache(const TextLayoutCache&) = delete;
    TextLayoutCache& operator=(const TextLayoutCache&) = delete;

    // Returns the line boxes for the request, computing and caching them on a miss. `max_lines ==
    // 0` means unlimited and is part of the key; the cached value is already truncated. The metrics
    // source id is part of the key, so stub and real-font entries never mix.
    const text::TextLayout& get(std::string_view text, const text::TextStyle& style,
                                const text::TextConstraints& constraints,
                                const PaintTextMetricsSource& source, std::uint32_t max_lines);

    // Drops every entry (font/metrics generation change).
    void invalidate();
    void clear();
    void set_enabled(bool enabled);
    [[nodiscard]] bool enabled() const {
        return config_.max_entries > 0 && config_.max_bytes > 0 && enabled_;
    }

    [[nodiscard]] TextLayoutCacheStats stats() const;

private:
    struct KeyView {
        std::string_view text;
        float width = 0.0f;
        float font_size = 0.0f;
        float letter_spacing = 0.0f;
        float word_spacing = 0.0f;
        float line_height = 0.0f;
        int font_weight = 0;
        bool italic = false;
        bool wrap = false;
        text::WhiteSpace white_space = text::WhiteSpace::Normal;
        text::TextTransform text_transform = text::TextTransform::None;
        std::uint32_t max_lines = 0;
        std::uint32_t metrics_source_id = 0;
        text::FontFeaturesId features{};
        text::TextSizeRunsId size_runs{};
        text::TextFeatureRunsId feature_runs{};
        float first_line_indent = 0.0f;
        float text_indent = 0.0f;
        std::uint64_t flow = 0;
    };

    struct Key {
        std::string text;
        float width = 0.0f;
        float font_size = 0.0f;
        float letter_spacing = 0.0f;
        float word_spacing = 0.0f;
        float line_height = 0.0f;
        int font_weight = 0;
        bool italic = false;
        bool wrap = false;
        text::WhiteSpace white_space = text::WhiteSpace::Normal;
        text::TextTransform text_transform = text::TextTransform::None;
        std::uint32_t max_lines = 0;
        std::uint32_t metrics_source_id = 0;
        text::FontFeaturesId features{};
        text::TextSizeRunsId size_runs{};
        text::TextFeatureRunsId feature_runs{};
        float first_line_indent = 0.0f;
        float text_indent = 0.0f;
        std::uint64_t flow = 0;
    };

    struct KeyLess {
        using is_transparent = void;

        bool operator()(const Key& lhs, const Key& rhs) const {
            return less(lhs, rhs);
        }
        bool operator()(const Key& lhs, const KeyView& rhs) const {
            return less(lhs, rhs);
        }
        bool operator()(const KeyView& lhs, const Key& rhs) const {
            return less(lhs, rhs);
        }

    private:
        // Total order over the key fields; floats compare by their exact IEEE bit pattern (no
        // epsilon), so -0.0 and +0.0 are distinct keys and NaN is not possible from paint input.
        template<typename Left, typename Right>
        static bool less(const Left& lhs, const Right& rhs) {
            const auto bits = [](float value) {
                std::uint32_t result = 0;
                static_assert(sizeof(result) == sizeof(value));
                std::memcpy(&result, &value, sizeof(result));
                return result;
            };
            if (lhs.metrics_source_id != rhs.metrics_source_id) {
                return lhs.metrics_source_id < rhs.metrics_source_id;
            }
            // OpenType features change glyph choice and advances, so they isolate entries.
            if (lhs.features != rhs.features) {
                return lhs.features < rhs.features;
            }
            if (lhs.size_runs != rhs.size_runs) {
                return lhs.size_runs < rhs.size_runs;
            }
            if (lhs.feature_runs != rhs.feature_runs) {
                return lhs.feature_runs < rhs.feature_runs;
            }
            if (bits(lhs.first_line_indent) != bits(rhs.first_line_indent)) {
                return bits(lhs.first_line_indent) < bits(rhs.first_line_indent);
            }
            if (bits(lhs.text_indent) != bits(rhs.text_indent)) {
                return bits(lhs.text_indent) < bits(rhs.text_indent);
            }
            if (lhs.flow != rhs.flow) {
                return lhs.flow < rhs.flow;
            }
            if (lhs.max_lines != rhs.max_lines) {
                return lhs.max_lines < rhs.max_lines;
            }
            if (lhs.wrap != rhs.wrap) {
                return lhs.wrap < rhs.wrap;
            }
            // Ordering only needs to be total; the mode isolates collapsing and break-spaces
            // layouts that share every other field.
            if (lhs.white_space != rhs.white_space) {
                return static_cast<int>(lhs.white_space) < static_cast<int>(rhs.white_space);
            }
            // `text-transform` changes the measured glyphs, so entries that differ only in it must
            // never share a slot.
            if (lhs.text_transform != rhs.text_transform) {
                return static_cast<int>(lhs.text_transform) < static_cast<int>(rhs.text_transform);
            }
            if (lhs.font_weight != rhs.font_weight) {
                return lhs.font_weight < rhs.font_weight;
            }
            if (lhs.italic != rhs.italic) {
                return lhs.italic < rhs.italic;
            }
            if (bits(lhs.font_size) != bits(rhs.font_size)) {
                return bits(lhs.font_size) < bits(rhs.font_size);
            }
            if (bits(lhs.letter_spacing) != bits(rhs.letter_spacing)) {
                return bits(lhs.letter_spacing) < bits(rhs.letter_spacing);
            }
            // `word-spacing` changes separator advances and therefore line boxes, so entries that
            // differ only in it must never share a slot.
            if (bits(lhs.word_spacing) != bits(rhs.word_spacing)) {
                return bits(lhs.word_spacing) < bits(rhs.word_spacing);
            }
            if (bits(lhs.line_height) != bits(rhs.line_height)) {
                return bits(lhs.line_height) < bits(rhs.line_height);
            }
            if (bits(lhs.width) != bits(rhs.width)) {
                return bits(lhs.width) < bits(rhs.width);
            }
            return lhs.text < rhs.text;
        }
    };

    struct Entry;
    using Map = std::map<Key, Entry, KeyLess>;

    // LRU list stores an iterator to the map node (map nodes are stable): the key text exists
    // exactly once, in the map. The returned layout reference is therefore stable until an
    // insert/evict, not until a hit.
    using Lru = std::list<typename Map::iterator>;

    struct Entry {
        text::TextLayout layout;
        std::size_t bytes = 0;
        Lru::iterator lru;
    };

    static std::size_t entry_bytes(const Key& key, const text::TextLayout& layout);
    void evict_one();
    void insert(Key key, text::TextLayout layout);
    [[nodiscard]] static text::TextLayout build(std::string_view text, const text::TextStyle& style,
                                                const text::TextConstraints& constraints,
                                                const PaintTextMetricsSource& source,
                                                std::uint32_t max_lines);

    TextLayoutCacheConfig config_;
    bool enabled_ = true;
    Map entries_;
    Lru lru_;
    std::size_t bytes_ = 0;
    text::TextLayout scratch_;
    TextLayoutCacheStats counters_;
};

} // namespace tessera::ui::paint

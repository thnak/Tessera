// SPDX-License-Identifier: MIT

#include "tessera/ui/text/text_measure_cache.hpp"

#include <bit>
#include <cstdint>
#include <list>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace tessera::ui::text {
namespace {

// What a measurement is keyed on. A lookup builds one of these from the caller's arguments - no
// string copy, no allocation - and an entry is compared against it in place.
struct KeyView {
    std::string_view text;
    const TextStyle* style;
    const TextConstraints* constraints;
};

struct Entry {
    std::string text;
    TextStyle style;
    TextConstraints constraints;
    TextMetrics metrics;
};

bool same_key(const Entry& entry, const KeyView& key) {
    const TextStyle& a = entry.style;
    const TextStyle& b = *key.style;
    return entry.text == key.text && a.font_size == b.font_size &&
           a.line_height == b.line_height && a.letter_spacing == b.letter_spacing &&
           a.word_spacing == b.word_spacing && a.features == b.features &&
           a.size_runs == b.size_runs && a.first_line_indent == b.first_line_indent &&
           a.font_weight == b.font_weight && a.italic == b.italic &&
           a.white_space == b.white_space && a.text_transform == b.text_transform &&
           entry.constraints.max_width == key.constraints->max_width &&
           entry.constraints.wrap == key.constraints->wrap;
}

void mix(std::size_t& seed, std::size_t value) {
    seed ^= value + 0x9e3779b97f4a7c15ULL + (seed << 6) + (seed >> 2);
}

std::size_t float_bits(float value) {
    return static_cast<std::size_t>(std::bit_cast<std::uint32_t>(value));
}

std::size_t hash_key(const KeyView& key) {
    std::size_t seed = std::hash<std::string_view>{}(key.text);
    mix(seed, float_bits(key.style->font_size));
    mix(seed, float_bits(key.style->line_height));
    mix(seed, float_bits(key.style->letter_spacing));
    mix(seed, float_bits(key.style->word_spacing));
    mix(seed, key.style->features.value);
    mix(seed, key.style->size_runs.value);
    mix(seed, float_bits(key.style->first_line_indent));
    mix(seed, static_cast<std::size_t>(key.style->font_weight));
    mix(seed, static_cast<std::size_t>(key.style->italic));
    mix(seed, static_cast<std::size_t>(key.style->white_space));
    mix(seed, static_cast<std::size_t>(key.style->text_transform));
    mix(seed, float_bits(key.constraints->max_width));
    mix(seed, static_cast<std::size_t>(key.constraints->wrap));
    return seed;
}

KeyView view_of(const Entry& entry) {
    return KeyView{entry.text, &entry.style, &entry.constraints};
}

using EntryList = std::list<Entry>;

// The index holds iterators into the list and nothing else: the entry owns its key, so a cached
// measurement costs one list node plus one hash node instead of two copies of the key (a 100 000
// entry cache was about 275 bytes per entry, and every lookup, hit or miss, copied the text).
struct IndexHash {
    using is_transparent = void;
    std::size_t operator()(const EntryList::iterator& it) const {
        return hash_key(view_of(*it));
    }
    std::size_t operator()(const KeyView& key) const {
        return hash_key(key);
    }
};

struct IndexEqual {
    using is_transparent = void;
    bool operator()(const EntryList::iterator& a, const EntryList::iterator& b) const {
        return a == b;
    }
    bool operator()(const EntryList::iterator& a, const KeyView& key) const {
        return same_key(*a, key);
    }
    bool operator()(const KeyView& key, const EntryList::iterator& a) const {
        return same_key(*a, key);
    }
};

} // namespace

struct TextMeasureCache::Impl {
    Impl(std::shared_ptr<const TextMeasurer> text_measurer, std::size_t max_entries)
        : measurer(std::move(text_measurer)),
          capacity(max_entries) {}

    std::shared_ptr<const TextMeasurer> measurer;
    std::size_t capacity = 0;
    EntryList entries;
    std::unordered_set<EntryList::iterator, IndexHash, IndexEqual> index;
    Stats stats;
    std::uint64_t generation = 0;
};

TextMeasureCache::TextMeasureCache(std::shared_ptr<const TextMeasurer> measurer,
                                   std::size_t capacity)
    : impl_(std::make_unique<Impl>(std::move(measurer), capacity)) {
    if (impl_->measurer == nullptr) {
        throw std::invalid_argument("text measure cache requires a measurer");
    }
    if (impl_->capacity == 0) {
        throw std::invalid_argument("text measure cache capacity must be greater than zero");
    }
}

TextMeasureCache::~TextMeasureCache() = default;
TextMeasureCache::TextMeasureCache(TextMeasureCache&&) noexcept = default;
TextMeasureCache& TextMeasureCache::operator=(TextMeasureCache&&) noexcept = default;

TextMetrics TextMeasureCache::measure(std::string_view text, const TextStyle& style,
                                      const TextConstraints& constraints) {
    const KeyView key{text, &style, &constraints};
    const auto found = impl_->index.find(key);
    if (found != impl_->index.end()) {
        const EntryList::iterator entry = *found;
        impl_->entries.splice(impl_->entries.begin(), impl_->entries, entry);
        ++impl_->stats.hits;
        return entry->metrics;
    }

    ++impl_->stats.misses;
    const TextMetrics metrics = impl_->measurer->measure(text, style, constraints);

    impl_->entries.push_front(Entry{std::string(text), style, constraints, metrics});
    impl_->index.insert(impl_->entries.begin());

    if (impl_->entries.size() > impl_->capacity) {
        auto last = std::prev(impl_->entries.end());
        impl_->index.erase(last);
        impl_->entries.erase(last);
        ++impl_->stats.evictions;
    }
    return metrics;
}

std::size_t TextMeasureCache::invalidate(std::string_view text) {
    ++impl_->generation;
    std::size_t removed = 0;
    for (auto it = impl_->entries.begin(); it != impl_->entries.end();) {
        if (it->text == text) {
            impl_->index.erase(it);
            it = impl_->entries.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    impl_->stats.invalidations += removed;
    return removed;
}

std::uint64_t TextMeasureCache::generation() const {
    return impl_->generation;
}

void TextMeasureCache::clear() {
    ++impl_->generation;
    impl_->entries.clear();
    impl_->index.clear();
    impl_->stats = Stats{};
}

std::size_t TextMeasureCache::size() const {
    return impl_->entries.size();
}

std::size_t TextMeasureCache::capacity() const {
    return impl_->capacity;
}

TextMeasureCache::Stats TextMeasureCache::stats() const {
    Stats result = impl_->stats;
    result.entries = impl_->entries.size();
    return result;
}

} // namespace tessera::ui::text

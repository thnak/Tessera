// SPDX-License-Identifier: MIT

#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/text/text_cache_key.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <cstdint>
#include <list>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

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
    std::size_t hash = 0;
    std::string text;
    TextStyle style;
    TextConstraints constraints;
    TextMetrics metrics;
};

bool same_key(const Entry& entry, const KeyView& key) {
    return entry.text == key.text && same_text_style(entry.style, *key.style) &&
           same_text_constraints(entry.constraints, *key.constraints);
}

using EntryList = std::list<Entry>;

// The index is a flat open-addressed table of (hash, list iterator): a lookup touches one bucket
// array slot and, on a matching hash, the entry itself. The std::unordered_set it replaces chased
// bucket -> hash node -> iterator -> entry (three dependent loads) and divided by a prime bucket
// count; at 12 000 text leaves that pointer chase was most of this function. The entry still owns
// its key and the list still carries the exact LRU order.
class FlatIndex {
public:
    FlatIndex()
        : slots_(kMinCapacity) {}

    // Returns the matching entry or an empty optional. A value-initialized list iterator is never
    // compared (the Debug STL aborts on it), so occupancy is an explicit flag.
    [[nodiscard]] std::optional<EntryList::iterator> find(const KeyView& key,
                                                          std::size_t hash) const {
        const std::size_t mask = slots_.size() - 1;
        for (std::size_t at = hash & mask;; at = (at + 1) & mask) {
            const Slot& slot = slots_[at];
            if (!slot.used()) {
                return std::nullopt;
            }
            if (slot.hash == hash && same_key(*slot.entry, key)) {
                return slot.entry;
            }
        }
    }

    void insert(EntryList::iterator entry, std::size_t hash) {
        if ((count_ + 1) * 2 > slots_.size()) {
            grow();
        }
        place(Slot{hash, true, entry});
        ++count_;
    }

    void erase(EntryList::iterator entry, std::size_t hash) {
        const std::size_t mask = slots_.size() - 1;
        std::size_t hole = hash & mask;
        while (slots_[hole].entry != entry) {
            hole = (hole + 1) & mask;
        }
        // Backward-shift deletion: pull later members of the probe run into the hole so no
        // tombstones are needed.
        for (std::size_t next = (hole + 1) & mask; slots_[next].used(); next = (next + 1) & mask) {
            const std::size_t home = slots_[next].hash & mask;
            const bool movable =
                hole <= next ? (home <= hole || home > next) : (home <= hole && home > next);
            if (movable) {
                slots_[hole] = slots_[next];
                hole = next;
            }
        }
        slots_[hole] = Slot{};
        --count_;
    }

    void clear() {
        std::fill(slots_.begin(), slots_.end(), Slot{});
        count_ = 0;
    }

private:
    static constexpr std::size_t kMinCapacity = 16;

    struct Slot {
        std::size_t hash = 0;
        bool occupied = false;
        EntryList::iterator entry{};
        [[nodiscard]] bool used() const {
            return occupied;
        }
    };

    void place(Slot slot) {
        const std::size_t mask = slots_.size() - 1;
        std::size_t at = slot.hash & mask;
        while (slots_[at].used()) {
            at = (at + 1) & mask;
        }
        slots_[at] = slot;
    }

    void grow() {
        std::vector<Slot> old(slots_.size() * 2);
        old.swap(slots_);
        for (const Slot& slot : old) {
            if (slot.used()) {
                place(slot);
            }
        }
    }

    std::vector<Slot> slots_;
    std::size_t count_ = 0;
};

} // namespace

struct TextMeasureCache::Impl {
    Impl(std::shared_ptr<const TextMeasurer> text_measurer, std::size_t max_entries)
        : measurer(std::move(text_measurer)),
          capacity(max_entries) {}

    std::shared_ptr<const TextMeasurer> measurer;
    std::size_t capacity = 0;
    EntryList entries;
    FlatIndex index;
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
    const std::size_t hash = hash_text_request(text, style, constraints);
    if (const auto found = impl_->index.find(key, hash)) {
        const EntryList::iterator entry = *found;
        impl_->entries.splice(impl_->entries.begin(), impl_->entries, entry);
        ++impl_->stats.hits;
        // Phase 1 promotion: the process-wide mirror of the cache-local Stats above, so a bench
        // or a test can attribute layout text work without owning a cache instance.
        perf::bump(perf::Counter::TextMeasureHit);
        return entry->metrics;
    }

    ++impl_->stats.misses;
    perf::bump(perf::Counter::TextMeasureMiss);
    const TextMetrics metrics = impl_->measurer->measure(text, style, constraints);

    impl_->entries.push_front(Entry{hash, std::string(text), style, constraints, metrics});
    impl_->index.insert(impl_->entries.begin(), hash);

    if (impl_->entries.size() > impl_->capacity) {
        auto last = std::prev(impl_->entries.end());
        impl_->index.erase(last, last->hash);
        impl_->entries.erase(last);
        ++impl_->stats.evictions;
        perf::bump(perf::Counter::TextMeasureEvict);
    }
    return metrics;
}

std::size_t TextMeasureCache::invalidate(std::string_view text) {
    ++impl_->generation;
    std::size_t removed = 0;
    for (auto it = impl_->entries.begin(); it != impl_->entries.end();) {
        if (it->text == text) {
            impl_->index.erase(it, it->hash);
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

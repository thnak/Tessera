// SPDX-License-Identifier: MIT
//
// A bounded LRU map from a text request (text, style, constraints) to a value, for the paint
// metrics source and the batched sink's glyph-shape cache: the same repaint of unchanged text
// asks the same question again, and answering it means shaping every word with HarfBuzz. The
// entry owns its key and the index is the flat open-addressed table the layout measure cache
// uses (text/detail/flat_text_index.hpp): a lookup copies nothing, touches one bucket-array slot
// and - on a matching hash - the entry itself, and an entry costs one list node plus one bucket
// slot. Not thread-safe, like the shaper whose results it keeps.
//
// Capacity note: at a capacity of N distinct requests the LRU holds the N most recent - past
// that it thrashes to zero hits (the same caveat as the layout cache). That is a sizing question
// for the callers who know their working set, not this container's; the flat index makes growing
// cheap, so a caller raising its N buys hits linearly.

#pragma once

#include "../text/detail/flat_text_index.hpp"
#include "tessera/ui/text/text_cache_key.hpp"

#include <cstddef>
#include <list>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::paint::detail {

template<typename Value> class TextRequestCache {
public:
    explicit TextRequestCache(std::size_t capacity)
        : capacity_(capacity) {}

    // The cached value, refreshed to most recent, or null. The pointer holds until the next insert.
    [[nodiscard]] const Value* find(std::string_view text, const text::TextStyle& style,
                                    const text::TextConstraints& constraints) {
        const text::detail::FlatKeyView key{text, &style, &constraints};
        const std::size_t hash = text::hash_text_request(text, style, constraints);
        const auto found = index_.find(key, hash);
        if (!found.has_value()) {
            return nullptr;
        }
        const typename List::iterator entry = *found;
        entries_.splice(entries_.begin(), entries_, entry);
        return &entry->value;
    }

    // Stores a value for a key find() missed, evicting the least recently used entry when full.
    const Value& insert(std::string_view text, const text::TextStyle& style,
                        const text::TextConstraints& constraints, Value value) {
        const std::size_t hash = text::hash_text_request(text, style, constraints);
        std::string key_text;
        key_text.assign(text);
        entries_.push_front(Entry{std::move(key_text), style, constraints, std::move(value)});
        index_.insert(entries_.begin(), hash);
        if (entries_.size() > capacity_) {
            const auto last = std::prev(entries_.end());
            index_.erase(last, hash_of(*last));
            entries_.erase(last);
        }
        return entries_.front().value;
    }

    [[nodiscard]] std::size_t size() const {
        return entries_.size();
    }

private:
    struct Entry {
        std::string text;
        text::TextStyle style;
        text::TextConstraints constraints;
        Value value;
    };
    using List = std::list<Entry>;

    // The evicted entry's own hash: its slot is found by probe order, and recomputing from the
    // entry (rather than trusting a stored copy) keeps one source of the request's hash.
    static std::size_t hash_of(const Entry& entry) {
        return text::hash_text_request(entry.text, entry.style, entry.constraints);
    }

    std::size_t capacity_;
    List entries_;
    text::detail::FlatTextIndex<Entry> index_;
};

} // namespace tessera::ui::paint::detail

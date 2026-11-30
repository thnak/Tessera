// SPDX-License-Identifier: MIT
//
// A bounded LRU map from a text request (text, style, constraints) to a value, for the paint
// metrics source: the same repaint of unchanged text asks the same question again, and answering it
// means shaping every word with HarfBuzz. The entry owns its key and the index holds iterators into
// the list, so a lookup copies nothing and an entry costs one list node plus one hash node. Not
// thread-safe, like the shaper whose results it keeps.

#pragma once

#include "tessera/ui/text/text_cache_key.hpp"

#include <cstddef>
#include <list>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace tessera::ui::paint::detail {

template<typename Value> class TextRequestCache {
public:
    explicit TextRequestCache(std::size_t capacity)
        : capacity_(capacity),
          index_(16, Hash{}, Equal{}) {}

    // The cached value, refreshed to most recent, or null. The pointer holds until the next insert.
    [[nodiscard]] const Value* find(std::string_view text, const text::TextStyle& style,
                                    const text::TextConstraints& constraints) {
        const auto found = index_.find(KeyView{text, &style, &constraints});
        if (found == index_.end()) {
            return nullptr;
        }
        const typename List::iterator entry = *found;
        entries_.splice(entries_.begin(), entries_, entry);
        return &entry->value;
    }

    // Stores a value for a key find() missed, evicting the least recently used entry when full.
    const Value& insert(std::string_view text, const text::TextStyle& style,
                        const text::TextConstraints& constraints, Value value) {
        entries_.push_front(Entry{std::string(text), style, constraints, std::move(value)});
        index_.insert(entries_.begin());
        if (entries_.size() > capacity_) {
            const auto last = std::prev(entries_.end());
            index_.erase(last);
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
    struct KeyView {
        std::string_view text;
        const text::TextStyle* style;
        const text::TextConstraints* constraints;
    };
    static bool same(const Entry& entry, const KeyView& key) {
        return entry.text == key.text && text::same_text_style(entry.style, *key.style) &&
               text::same_text_constraints(entry.constraints, *key.constraints);
    }
    struct Hash {
        using is_transparent = void;
        std::size_t operator()(const typename List::iterator& it) const {
            return text::hash_text_request(it->text, it->style, it->constraints);
        }
        std::size_t operator()(const KeyView& key) const {
            return text::hash_text_request(key.text, *key.style, *key.constraints);
        }
    };
    struct Equal {
        using is_transparent = void;
        bool operator()(const typename List::iterator& a, const typename List::iterator& b) const {
            return a == b;
        }
        bool operator()(const typename List::iterator& a, const KeyView& key) const {
            return same(*a, key);
        }
        bool operator()(const KeyView& key, const typename List::iterator& a) const {
            return same(*a, key);
        }
    };

    std::size_t capacity_;
    List entries_;
    std::unordered_set<typename List::iterator, Hash, Equal> index_;
};

} // namespace tessera::ui::paint::detail

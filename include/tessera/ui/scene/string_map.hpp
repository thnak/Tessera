// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The runtime of the IR `map<string,V>` type (ADR-111 item 4, docs/specs/ir-v1.md section 2): an
// insertion-ordered map with string keys. It is a value like a list: `with` and `without` return a
// changed copy and never mutate, so a state of this type is replaced whole, as React state is.
// Lookups are linear, which suits the small keyed collections a UI state holds; a large index is
// not what the type is for. A missing key reads as `V{}`, the IR zero value, so a read is total.
namespace tessera::ui {

template<typename V> class StringMap {
public:
    using Entry = std::pair<std::string, V>;

    StringMap() = default;
    // Later entries win on a repeated key, and the first position of a key is kept.
    StringMap(std::initializer_list<Entry> entries) {
        for (const Entry& entry : entries) {
            assign(entry.first, entry.second);
        }
    }

    [[nodiscard]] bool has(std::string_view key) const {
        return find(key) != nullptr;
    }

    [[nodiscard]] V get(std::string_view key) const {
        const V* value = find(key);
        return value != nullptr ? *value : V{};
    }

    [[nodiscard]] StringMap with(std::string_view key, V value) const {
        StringMap copy = *this;
        copy.assign(std::string(key), std::move(value));
        return copy;
    }

    [[nodiscard]] StringMap without(std::string_view key) const {
        StringMap copy;
        for (const Entry& entry : entries_) {
            if (entry.first != key) {
                copy.entries_.push_back(entry);
            }
        }
        return copy;
    }

    [[nodiscard]] std::vector<std::string> keys() const {
        std::vector<std::string> out;
        out.reserve(entries_.size());
        for (const Entry& entry : entries_) {
            out.push_back(entry.first);
        }
        return out;
    }

    // `Object.values(m)` (issue #1533): the values in insertion order.
    [[nodiscard]] std::vector<V> values() const {
        std::vector<V> out;
        out.reserve(entries_.size());
        for (const Entry& entry : entries_) {
            out.push_back(entry.second);
        }
        return out;
    }

    [[nodiscard]] std::size_t size() const {
        return entries_.size();
    }
    [[nodiscard]] auto begin() const {
        return entries_.begin();
    }
    [[nodiscard]] auto end() const {
        return entries_.end();
    }

    // Order-sensitive, which is also what a change check wants: the same entries in another order
    // iterate differently.
    friend bool operator==(const StringMap&, const StringMap&) = default;

private:
    const V* find(std::string_view key) const {
        for (const Entry& entry : entries_) {
            if (entry.first == key) {
                return &entry.second;
            }
        }
        return nullptr;
    }

    void assign(std::string key, V value) {
        for (Entry& entry : entries_) {
            if (entry.first == key) {
                entry.second = std::move(value);
                return;
            }
        }
        entries_.emplace_back(std::move(key), std::move(value));
    }

    std::vector<Entry> entries_;
};

} // namespace tessera::ui

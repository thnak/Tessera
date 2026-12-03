// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace tessera::ui {

// The reuse pool of a keyed list reconcile (generated `apply_list_*`): the previous table's keys,
// looked up by hash. Each key's slots are chained in ascending order, so `take` hands out the
// lowest slot not yet claimed with an equal key, exactly what a scan of the table in slot order
// finds, in O(1) instead of O(table). The keys must outlive the index.
class ListKeyIndex {
public:
    static constexpr std::size_t kNone = static_cast<std::size_t>(-1);

    explicit ListKeyIndex(const std::vector<std::string>& keys)
        : next_(keys.size(), kNone) {
        heads_.reserve(keys.size());
        for (std::size_t slot = keys.size(); slot-- > 0;) {
            const auto [entry, fresh] = heads_.try_emplace(std::string_view(keys[slot]), slot);
            if (!fresh) {
                next_[slot] = entry->second;
                entry->second = slot;
            }
        }
    }

    // The lowest unclaimed slot whose key equals `key`, now claimed, or kNone.
    [[nodiscard]] std::size_t take(std::string_view key) {
        const auto found = heads_.find(key);
        if (found == heads_.end()) {
            return kNone;
        }
        const std::size_t slot = found->second;
        if (next_[slot] == kNone) {
            heads_.erase(found);
        } else {
            found->second = next_[slot];
        }
        return slot;
    }

private:
    std::unordered_map<std::string_view, std::size_t> heads_;
    std::vector<std::size_t> next_;
};

// The keys the new table has taken so far, for the duplicate-key check of the same reconcile. An
// added view must stay valid (the generated table is sized up front, so its strings do not move).
class ListKeySet {
public:
    explicit ListKeySet(std::size_t expected) {
        keys_.reserve(expected);
    }
    [[nodiscard]] bool contains(std::string_view key) const {
        return keys_.contains(key);
    }
    void add(std::string_view key) {
        keys_.insert(key);
    }

private:
    std::unordered_set<std::string_view> keys_;
};

} // namespace tessera::ui

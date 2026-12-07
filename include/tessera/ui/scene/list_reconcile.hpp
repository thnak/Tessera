// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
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

// Rows a keyed list removed (a filter, a search) and may get back (issue #1450). A removed row's
// node subtree and its component instance are kept here, unmounted and off the scheduler, so a
// key that returns re-attaches its subtree instead of building it again: the node allocations
// and the style entries are not paid twice, and the instance keeps its state. Bounded: past
// `kParkedRowsMax` rows the oldest parked row is destroyed. Generated lists only; a windowed or
// virtual list realizes rows by position and never parks.
inline constexpr std::size_t kParkedRowsMax = 512;

template<class Entry> class ParkedRows {
public:
    [[nodiscard]] std::size_t size() const {
        return rows_.size();
    }

    // Moves the row parked under `key` into `out`; false when there is none.
    [[nodiscard]] bool take(std::string_view key, Entry& out) {
        const auto found = rows_.find(key);
        if (found == rows_.end()) {
            return false;
        }
        out = std::move(found->second.entry);
        rows_.erase(found);
        return true;
    }

    // Parks a row; the oldest ones are destroyed beyond the bound. A key already parked is
    // replaced.
    void park(std::string key, Entry entry) {
        const std::uint64_t stamp = ++stamp_;
        order_.emplace_back(key, stamp);
        rows_.insert_or_assign(std::move(key), Slot{stamp, std::move(entry)});
        while (rows_.size() > kParkedRowsMax) {
            evict_oldest();
        }
        // Taken rows leave a stale record in `order_`; compact once they outnumber the live ones.
        if (order_.size() > 2 * kParkedRowsMax + rows_.size()) {
            std::deque<std::pair<std::string, std::uint64_t>> live;
            for (auto& record : order_) {
                const auto found = rows_.find(record.first);
                if (found != rows_.end() && found->second.stamp == record.second) {
                    live.push_back(std::move(record));
                }
            }
            order_ = std::move(live);
        }
    }

    // Calls `visit(const Entry&)` for every parked row, in no order.
    template<class Visit> void for_each(Visit&& visit) const {
        for (const auto& row : rows_) {
            visit(row.second.entry);
        }
    }

private:
    struct Slot {
        std::uint64_t stamp = 0;
        Entry entry;
    };
    struct Hash {
        using is_transparent = void;
        std::size_t operator()(std::string_view key) const {
            return std::hash<std::string_view>{}(key);
        }
    };

    void evict_oldest() {
        while (!order_.empty()) {
            const auto record = std::move(order_.front());
            order_.pop_front();
            const auto found = rows_.find(record.first);
            if (found != rows_.end() && found->second.stamp == record.second) {
                rows_.erase(found);
                return;
            }
        }
    }

    std::unordered_map<std::string, Slot, Hash, std::equal_to<>> rows_;
    std::deque<std::pair<std::string, std::uint64_t>> order_;
    std::uint64_t stamp_ = 0;
};

} // namespace tessera::ui

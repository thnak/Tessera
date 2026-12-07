// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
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
// and the style entries are not paid twice, and the instance keeps its state. Generated lists
// only; a windowed or virtual list realizes rows by position and never parks.
//
// Bounded two ways (ADR-095, Amendment 1). The count never exceeds
// max(kParkedRowsFloor, the most rows the list ever had live at once), so a list retains no more
// nodes than the app already realized at its peak and a search over a big list keeps its rows;
// the oldest parked row is destroyed first. A row parked more than kParkedRowsMaxAge reconcile
// passes ago is destroyed too, so a list that shrank for good lets go of its rows. Both rules
// count passes, never time.
inline constexpr std::size_t kParkedRowsFloor = 512;
inline constexpr std::uint64_t kParkedRowsMaxAge = 256;

template<class Entry> class ParkedRows {
public:
    [[nodiscard]] std::size_t size() const {
        return rows_.size();
    }

    // The count the table may hold now.
    [[nodiscard]] std::size_t bound() const {
        return peak_live_ > kParkedRowsFloor ? peak_live_ : kParkedRowsFloor;
    }

    // The most rows the list has had live at once, as reported by begin_pass.
    [[nodiscard]] std::size_t peak_live() const {
        return peak_live_;
    }

    // Starts a reconcile pass: `live_before` and `live_after` are the list's row counts before and
    // after it. Raises the peak and destroys rows parked too many passes ago. Allocation-free.
    void begin_pass(std::size_t live_before, std::size_t live_after) {
        ++pass_;
        peak_live_ = std::max({peak_live_, live_before, live_after});
        while (!order_.empty() && pass_ - order_.front().pass > kParkedRowsMaxAge) {
            const Record record = std::move(order_.front());
            order_.pop_front();
            const auto found = rows_.find(record.key);
            if (found != rows_.end() && found->second.stamp == record.stamp) {
                rows_.erase(found);
            }
        }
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

    // Parks a row; the oldest ones are destroyed beyond bound(). A key already parked is
    // replaced.
    void park(std::string key, Entry entry) {
        const std::uint64_t stamp = ++stamp_;
        order_.push_back(Record{key, stamp, pass_});
        rows_.insert_or_assign(std::move(key), Slot{stamp, std::move(entry)});
        const std::size_t limit = bound();
        while (rows_.size() > limit) {
            evict_oldest();
        }
        // Taken rows leave a stale record in `order_`; compact once they outnumber the live ones.
        if (order_.size() > 2 * limit + rows_.size()) {
            std::deque<Record> live;
            for (auto& record : order_) {
                const auto found = rows_.find(record.key);
                if (found != rows_.end() && found->second.stamp == record.stamp) {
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
    struct Record {
        std::string key;
        std::uint64_t stamp = 0;
        std::uint64_t pass = 0;
    };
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
            const Record record = std::move(order_.front());
            order_.pop_front();
            const auto found = rows_.find(record.key);
            if (found != rows_.end() && found->second.stamp == record.stamp) {
                rows_.erase(found);
                return;
            }
        }
    }

    std::unordered_map<std::string, Slot, Hash, std::equal_to<>> rows_;
    std::deque<Record> order_;
    std::uint64_t stamp_ = 0;
    std::uint64_t pass_ = 0;
    std::size_t peak_live_ = 0;
};

} // namespace tessera::ui

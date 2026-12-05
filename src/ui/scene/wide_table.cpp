// SPDX-License-Identifier: MIT

#include "wide_table.hpp"

#include <algorithm>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace tessera::ui::wide {

namespace {

struct Table {
    std::mutex lock;
    // Node-based, so a reference to an entry survives other entries coming and going.
    std::unordered_map<const Node*, std::unique_ptr<WideEntry>> entries;
};

Table& table() {
    static Table instance;
    return instance;
}

} // namespace

WideEntry* wide_find(const Node* parent) {
    Table& t = table();
    const std::lock_guard guard(t.lock);
    const auto it = t.entries.find(parent);
    return it == t.entries.end() ? nullptr : it->second.get();
}

WideEntry& wide_reset(const Node* parent, std::vector<std::uint32_t> dirty) {
    Table& t = table();
    const std::lock_guard guard(t.lock);
    std::unique_ptr<WideEntry>& slot = t.entries[parent];
    if (!slot) {
        slot = std::make_unique<WideEntry>();
    }
    slot->dirty = std::move(dirty);
    slot->clear_y();
    slot->hint = 0;
    return *slot;
}

void wide_erase(const Node* parent) {
    Table& t = table();
    const std::lock_guard guard(t.lock);
    t.entries.erase(parent);
}

void wide_add_dirty(WideEntry& entry, std::uint32_t position) {
    auto& list = entry.dirty;
    if (list.empty() || list.back() < position) {
        list.push_back(position);
        return;
    }
    const auto at = std::lower_bound(list.begin(), list.end(), position);
    if (at == list.end() || *at != position) {
        list.insert(at, position);
    }
}

void wide_shift_insert(WideEntry& entry, std::uint32_t at) {
    entry.clear_y();
    const auto first = std::lower_bound(entry.dirty.begin(), entry.dirty.end(), at);
    for (auto it = first; it != entry.dirty.end(); ++it) {
        ++*it;
    }
}

void wide_shift_remove(WideEntry& entry, std::uint32_t at) {
    entry.clear_y();
    auto first = std::lower_bound(entry.dirty.begin(), entry.dirty.end(), at);
    if (first != entry.dirty.end() && *first == at) {
        first = entry.dirty.erase(first);
    }
    for (auto it = first; it != entry.dirty.end(); ++it) {
        --*it;
    }
}

} // namespace tessera::ui::wide

// SPDX-License-Identifier: MIT

#include "tessera/ui/style/style_interner.hpp"

#include <algorithm>
#include <functional>
#include <iterator>
#include <string_view>
#include <utility>

namespace tessera::ui::style {

// Same custom properties: the very block, or equal contents (an empty block is no block).
bool StyleInterner::same_custom(const ComputedStyle::Storage& left,
                                const ComputedStyle::Storage& right) {
    if (left.custom == right.custom) {
        return true;
    }
    static const ComputedStyle::Entries kNone;
    const auto entries_of = [](const ComputedStyle::Storage& storage) -> const auto& {
        return storage.custom != nullptr ? storage.custom->entries : kNone;
    };
    return entries_of(left) == entries_of(right);
}

std::uint64_t StyleInterner::hash_of(const ComputedStyle& style) {
    const ComputedStyle::Storage& storage = *style.properties_;
    std::uint64_t hash = reinterpret_cast<std::uintptr_t>(storage.defaults.get());
    // Typed indices mean nothing outside their tables; two styles with equal typed payloads over
    // different tables are not the same style. A style with no typed entry does not depend on them.
    if (!storage.typed.empty()) {
        hash ^=
            reinterpret_cast<std::uintptr_t>(storage.typed_tables.get()) * 0x9E3779B97F4A7C15ULL;
    }
    const std::hash<std::string_view> hasher;
    for (const auto& [name, value] : storage.entries) {
        hash = (hash ^ hasher(name)) * 0x9E3779B97F4A7C15ULL;
        hash = (hash ^ hasher(value)) * 0xBF58476D1CE4E5B9ULL;
        hash ^= hash >> 29;
    }
    for (const ComputedValue& value : storage.typed) {
        hash = (hash ^ static_cast<std::uint64_t>(value.id)) * 0x9E3779B97F4A7C15ULL;
        hash = (hash ^ ((static_cast<std::uint64_t>(value.tag) << 8U) |
                        static_cast<std::uint64_t>(value.unit))) *
               0xBF58476D1CE4E5B9ULL;
        hash = (hash ^ value.payload) * 0x94D049BB133111EBULL;
        hash ^= hash >> 29;
    }
    // The custom block is hashed once and the result kept with the block: a hundred-entry theme
    // shared by every node is not re-read for each of them.
    if (const ComputedStyle::CustomBlock* block = storage.custom.get();
        block != nullptr && !block->entries.empty()) {
        std::uint64_t block_hash = block->hash.load(std::memory_order_relaxed);
        if (block_hash == 0) {
            block_hash = 0x94D049BB133111EBULL;
            for (const auto& [name, value] : block->entries) {
                block_hash = (block_hash ^ hasher(name)) * 0x9E3779B97F4A7C15ULL;
                block_hash = (block_hash ^ hasher(value)) * 0xBF58476D1CE4E5B9ULL;
                block_hash ^= block_hash >> 29;
            }
            block_hash |= 1; // zero means "not computed"
            block->hash.store(block_hash, std::memory_order_relaxed);
        }
        hash = (hash ^ block_hash) * 0x9E3779B97F4A7C15ULL;
    }
    return hash;
}

ComputedStyle StyleInterner::intern(ComputedStyle style) {
    if (style.properties_ == nullptr) {
        return style;
    }
    const std::uint64_t hash = hash_of(style);
    const std::lock_guard<std::mutex> lock(mutex_);
    const auto [first, last] = table_.equal_range(hash);
    for (auto it = first; it != last; ++it) {
        const std::shared_ptr<ComputedStyle::Storage> held =
            std::static_pointer_cast<ComputedStyle::Storage>(it->second.lock());
        if (held == nullptr) {
            continue;
        }
        if (held == style.properties_) {
            return style;
        }
        // Holding `held` makes its count at least two, so its owner clones before any mutation:
        // the comparison cannot race with an in-place write.
        if (held->defaults == style.properties_->defaults &&
            (style.properties_->typed.empty() ||
             held->typed_tables == style.properties_->typed_tables) &&
            held->entries == style.properties_->entries &&
            held->typed == style.properties_->typed && same_custom(*held, *style.properties_)) {
            style.properties_ = held;
            return style;
        }
    }
    if (table_.size() >= sweep_at_) {
        std::erase_if(table_, [](const auto& entry) { return entry.second.expired(); });
        sweep_at_ = std::max<std::size_t>(1024, table_.size() * 2);
    }
    table_.emplace(hash, std::weak_ptr<void>(style.properties_));
    return style;
}

std::size_t StyleInterner::size() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return table_.size();
}

} // namespace tessera::ui::style

// SPDX-License-Identifier: MIT

#include "tessera/ui/style/style_interner.hpp"

#include <algorithm>
#include <functional>
#include <iterator>
#include <string_view>
#include <utility>

namespace tessera::ui::style {

std::uint64_t StyleInterner::hash_of(const ComputedStyle& style) {
    const ComputedStyle::Storage& storage = *style.properties_;
    std::uint64_t hash = reinterpret_cast<std::uintptr_t>(storage.defaults.get());
    const std::hash<std::string_view> hasher;
    for (const auto& [name, value] : storage.entries) {
        hash = (hash ^ hasher(name)) * 0x9E3779B97F4A7C15ULL;
        hash = (hash ^ hasher(value)) * 0xBF58476D1CE4E5B9ULL;
        hash ^= hash >> 29;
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
            held->entries == style.properties_->entries) {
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

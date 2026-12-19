// SPDX-License-Identifier: MIT

#include "tessera/ui/style/properties/matched_style_memo.hpp"

#include <algorithm>
#include <unordered_map>
#include <utility>
#include <vector>

namespace tessera::ui::style {

namespace {

// A distinct (parent, matched list) pair per entry; a scene has a handful per stylesheet, so this
// bound only matters for a pathological one, which falls back to rebuilding.
constexpr std::size_t kMaxEntries = 4096;

std::uint64_t mix(std::uint64_t state, std::uint64_t value) {
    state = (state ^ value) * 0x9E3779B97F4A7C15ULL;
    return state ^ (state >> 29);
}

} // namespace

struct MatchedStyleMemo::Impl {
    struct Entry {
        bool has_parent = false;
        ComputedStyle parent; // keeps the parent's storage alive, so its identity cannot be reused
        std::vector<Item> items;
        ComputedStyle result;
    };

    static std::uint64_t hash_of(const ComputedStyle* parent, std::span<const Item> items) {
        std::uint64_t state = parent != nullptr ? 0x51ED270B3C1D9A47ULL : 0x2545F4914F6CDD1DULL;
        if (parent != nullptr) {
            state = mix(state, reinterpret_cast<std::uintptr_t>(parent->identity().get()));
        }
        for (const Item& item : items) {
            state = mix(state, item.rule);
            state = mix(state, item.specificity.ids);
            state = mix(state, item.specificity.classes);
            state = mix(state, item.specificity.types);
        }
        return state;
    }

    std::unordered_multimap<std::uint64_t, Entry> table;
};

MatchedStyleMemo::MatchedStyleMemo()
    : impl_(std::make_unique<Impl>()) {}
MatchedStyleMemo::~MatchedStyleMemo() = default;
MatchedStyleMemo::MatchedStyleMemo(const MatchedStyleMemo&)
    : impl_(std::make_unique<Impl>()) {}
MatchedStyleMemo& MatchedStyleMemo::operator=(const MatchedStyleMemo&) {
    clear();
    return *this;
}
MatchedStyleMemo::MatchedStyleMemo(MatchedStyleMemo&&) noexcept = default;
MatchedStyleMemo& MatchedStyleMemo::operator=(MatchedStyleMemo&&) noexcept = default;

const ComputedStyle* MatchedStyleMemo::find(const ComputedStyle* parent,
                                            std::span<const Item> items) const {
    if (impl_ == nullptr) {
        return nullptr;
    }
    const auto [first, last] = impl_->table.equal_range(Impl::hash_of(parent, items));
    for (auto at = first; at != last; ++at) {
        const Impl::Entry& entry = at->second;
        if (entry.has_parent != (parent != nullptr)) {
            continue;
        }
        if (parent != nullptr && !parent->has_identity(entry.parent.identity())) {
            continue;
        }
        if (std::equal(entry.items.begin(), entry.items.end(), items.begin(), items.end())) {
            return &entry.result;
        }
    }
    return nullptr;
}

void MatchedStyleMemo::store(const ComputedStyle* parent, std::span<const Item> items,
                             const ComputedStyle& result) {
    if (impl_ == nullptr) {
        impl_ = std::make_unique<Impl>();
    }
    if (impl_->table.size() >= kMaxEntries) {
        impl_->table.clear();
    }
    Impl::Entry entry;
    entry.has_parent = parent != nullptr;
    if (parent != nullptr) {
        entry.parent = *parent;
    }
    entry.items.assign(items.begin(), items.end());
    entry.result = result;
    impl_->table.emplace(Impl::hash_of(parent, items), std::move(entry));
}

void MatchedStyleMemo::clear() {
    if (impl_ != nullptr) {
        impl_->table.clear();
    }
}

std::size_t MatchedStyleMemo::size() const {
    return impl_ != nullptr ? impl_->table.size() : 0;
}

} // namespace tessera::ui::style

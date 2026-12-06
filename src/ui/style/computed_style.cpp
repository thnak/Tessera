// SPDX-License-Identifier: MIT
//
// The storage behind `ComputedStyle` (issue #735, slices E and F): the sorted delta over the
// registry's shared defaults, the custom-property block shared with descendants, copy on write, and
// the lookups and writers on top of them. The cascade itself (declaration ordering, keyword
// handling, `compute_style`) stays in cascade.cpp.

#include "tessera/ui/style/cascade.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>

namespace tessera::ui::style {

namespace {
// Defined with `ComputedStyle::lower_bound` below; the custom-property paths above it use it too.
ComputedStyle::Entries::const_iterator lower_bound_in(const ComputedStyle::Entries& values,
                                                      std::string_view normalized);
} // namespace

void ComputedStyle::set(std::string property, std::string value) {
    set_normalized(normalize_property(property), std::move(value));
}

const ComputedStyle::Entries& ComputedStyle::empty_entries() {
    static const Entries kEmpty;
    return kEmpty;
}

// Where each registered property sits in the delta, by `PropertyId`: a lookup by id is one array
// read instead of a binary search over name strings. Built on first use for a storage and dropped
// with the other derived values when the storage is mutated (`mutable_entries`); 255 means "not in
// the delta".
struct ComputedStyle::IdIndex {
    std::array<std::uint8_t, kPropertyCount> slot;
    IdIndex() {
        slot.fill(kAbsent);
    }
    static constexpr std::uint8_t kAbsent = 255;
};

struct ComputedStyle::Derived {
    std::atomic<std::uint64_t> digest{0};
    std::atomic<IdIndex*> by_id{nullptr};
    struct Slot {
        std::atomic<void*> value{nullptr};
        void (*release)(void*) = nullptr; // written once by the thread that stored `value`
    };
    Slot slots[static_cast<std::size_t>(DerivedSlot::Count)];

    ~Derived() {
        delete by_id.load(std::memory_order_relaxed);
        for (Slot& slot : slots) {
            if (void* value = slot.value.load(std::memory_order_relaxed)) {
                slot.release(value);
            }
        }
    }
};

ComputedStyle::Storage::~Storage() {
    delete derived.load(std::memory_order_relaxed);
}

std::uint64_t ComputedStyle::cached_digest() const noexcept {
    if (properties_ == nullptr) {
        return 0;
    }
    const Derived* table = properties_->derived.load(std::memory_order_acquire);
    return table != nullptr ? table->digest.load(std::memory_order_relaxed) : 0;
}

void ComputedStyle::cache_digest(std::uint64_t digest) const {
    if (properties_ == nullptr) {
        return;
    }
    Derived* table = properties_->derived.load(std::memory_order_acquire);
    if (table == nullptr) {
        auto* fresh = new Derived;
        if (properties_->derived.compare_exchange_strong(table, fresh, std::memory_order_acq_rel)) {
            table = fresh;
        } else {
            delete fresh;
        }
    }
    table->digest.store(digest == 0 ? 1 : digest, std::memory_order_relaxed);
}

const void* ComputedStyle::derived_get(DerivedSlot slot) const noexcept {
    const Derived* table = properties_->derived.load(std::memory_order_acquire);
    return table != nullptr
               ? table->slots[static_cast<std::size_t>(slot)].value.load(std::memory_order_acquire)
               : nullptr;
}

const void* ComputedStyle::derived_publish(DerivedSlot slot, void* value,
                                           void (*release)(void*)) const {
    Derived* table = properties_->derived.load(std::memory_order_acquire);
    if (table == nullptr) {
        auto* fresh = new Derived;
        if (properties_->derived.compare_exchange_strong(table, fresh, std::memory_order_acq_rel)) {
            table = fresh;
        } else {
            delete fresh; // lost the race: `table` now holds the winner
        }
    }
    Derived::Slot& target = table->slots[static_cast<std::size_t>(slot)];
    void* expected = nullptr;
    if (target.value.compare_exchange_strong(expected, value, std::memory_order_acq_rel)) {
        target.release = release;
        return value;
    }
    release(value);
    return expected;
}

ComputedStyle::Entries& ComputedStyle::mutable_entries() {
    if (properties_ == nullptr) {
        properties_ = std::make_shared<Storage>();
    } else if (properties_.use_count() > 1) {
        properties_ = clone_storage(*properties_, 0);
    } else {
        delete properties_->derived.exchange(nullptr, std::memory_order_acq_rel); // digest too
    }
    return properties_->entries;
}

std::shared_ptr<ComputedStyle::Storage> ComputedStyle::clone_storage(const Storage& from,
                                                                     std::size_t extra) {
    // The clone is a delta over the same defaults: they are immutable and shared, so the copy keeps
    // the pointer rather than dropping it. The custom block is shared too, not copied: it is
    // immutable while shared, and `mutable_custom` clones it only when a custom property changes.
    auto fresh = std::make_shared<Storage>();
    fresh->entries.reserve(from.entries.size() + extra);
    fresh->entries.assign(from.entries.begin(), from.entries.end());
    fresh->custom = from.custom;
    fresh->defaults = from.defaults;
    return fresh;
}

ComputedStyle::Entries& ComputedStyle::mutable_custom() {
    (void)mutable_entries(); // unique storage, digest dropped
    std::shared_ptr<CustomBlock>& block = properties_->custom;
    if (block == nullptr) {
        block = std::make_shared<CustomBlock>();
    } else if (block.use_count() > 1) {
        block = std::make_shared<CustomBlock>(block->entries);
    } else {
        block->hash.store(0, std::memory_order_relaxed);
        block->resolved.store(false, std::memory_order_relaxed);
    }
    return block->entries;
}

void ComputedStyle::adopt_custom_properties(const ComputedStyle& from) {
    const std::shared_ptr<CustomBlock>* held =
        from.properties_ != nullptr ? &from.properties_->custom : nullptr;
    if (held == nullptr || *held == nullptr) {
        return;
    }
    (void)mutable_entries();
    properties_->custom = *held;
}

bool ComputedStyle::custom_properties_resolved() const noexcept {
    const CustomBlock* block = custom_block();
    return block == nullptr || block->resolved.load(std::memory_order_relaxed);
}

void ComputedStyle::mark_custom_properties_resolved() const noexcept {
    if (const CustomBlock* block = custom_block()) {
        block->resolved.store(true, std::memory_order_relaxed);
    }
}

bool ComputedStyle::custom_entries_equal(const ComputedStyle& other) const {
    return custom_block() == other.custom_block() || custom_entries() == other.custom_entries();
}

void ComputedStyle::reserve_for_set(std::size_t count) {
    if (count == 0) {
        return;
    }
    if (properties_ != nullptr && properties_.use_count() > 1) {
        properties_ = clone_storage(*properties_, count);
        return;
    }
    Entries& own = mutable_entries();
    own.reserve(own.size() + count);
}

void ComputedStyle::attach_defaults(std::shared_ptr<const StyleDefaults> defaults) {
    if (properties_ == nullptr) {
        if (defaults == nullptr) {
            return;
        }
        properties_ = std::make_shared<Storage>();
    } else if (properties_.use_count() > 1) {
        properties_ = clone_storage(*properties_, 0);
    }
    properties_->defaults = std::move(defaults);
    // The effective style changed even though the delta did not, so a digest folded from the old
    // defaults is stale.
    delete properties_->derived.exchange(nullptr, std::memory_order_acq_rel);
}

void ComputedStyle::erase_all(std::vector<std::string> names) {
    if (names.empty()) {
        return;
    }
    for (std::string& name : names) {
        name = normalize_property(name);
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    // One delete pass over a sorted delta, instead of a binary search and a vector erase (a move of
    // every later entry) per property: the latter is quadratic for a theme with many invalid custom
    // properties. Gate each delta separately, so a batch that matches nothing leaves shared storage
    // untouched, exactly as single `erase` calls would.
    const auto matches = [&names](std::string_view name) {
        return std::binary_search(names.begin(), names.end(), name);
    };
    const auto any_present = [&matches](const Entries& values) {
        return std::any_of(values.begin(), values.end(),
                           [&](const auto& entry) { return matches(entry.first); });
    };
    if (any_present(entries())) {
        std::erase_if(mutable_entries(), [&](const auto& entry) { return matches(entry.first); });
    }
    if (any_present(custom_entries())) {
        std::erase_if(mutable_custom(), [&](const auto& entry) { return matches(entry.first); });
    }
}

void ComputedStyle::erase(std::string_view property) {
    const std::string normalized = normalize_property(property);
    if (is_custom_name(normalized)) {
        const Entries& block = custom_entries();
        const auto at = lower_bound_in(block, normalized);
        if (at != block.end() && at->first == normalized) {
            const auto index = at - block.cbegin();
            Entries& mutable_values = mutable_custom();
            mutable_values.erase(mutable_values.begin() + index);
        }
        return;
    }
    const auto found = lower_bound(normalized);
    if (found != entries().end() && found->first == normalized) {
        const auto index = found - entries().cbegin();
        Entries& mutable_values = mutable_entries();
        mutable_values.erase(mutable_values.begin() + index);
    }
}

namespace {

using Entries = ComputedStyle::Entries;

Entries::const_iterator lower_bound_in(const Entries& values, std::string_view normalized) {
    // Names mostly differ in their first byte, so decide on it before calling into a full compare.
    const auto less = [](std::string_view left, std::string_view right) {
        if (!left.empty() && !right.empty() && left.front() != right.front()) {
            return static_cast<unsigned char>(left.front()) <
                   static_cast<unsigned char>(right.front());
        }
        return left < right;
    };
    auto first = values.begin();
    auto count = values.end() - first;
    while (count > 0) {
        const auto half = count / 2;
        const auto middle = first + half;
        if (less(middle->first, normalized)) {
            first = middle + 1;
            count -= half + 1;
        } else {
            count = half;
        }
    }
    return first;
}

} // namespace

ComputedStyle::Entries::const_iterator
ComputedStyle::lower_bound(std::string_view normalized) const {
    return lower_bound_in(entries(), normalized);
}

StyleValue ComputedStyle::find(std::string_view property) const {
    // Property names are almost always already lower case; only materialise a copy when not.
    const bool lower = std::none_of(property.begin(), property.end(),
                                    [](unsigned char c) { return c >= 'A' && c <= 'Z'; });
    if (lower) {
        return find_normalized(property);
    }
    return find_normalized(normalize_property(property));
}

const ComputedStyle::IdIndex* ComputedStyle::id_index() const {
    Derived* table = properties_->derived.load(std::memory_order_acquire);
    if (table == nullptr) {
        auto* fresh = new Derived;
        if (properties_->derived.compare_exchange_strong(table, fresh, std::memory_order_acq_rel)) {
            table = fresh;
        } else {
            delete fresh;
        }
    }
    if (const IdIndex* built = table->by_id.load(std::memory_order_acquire)) {
        return built;
    }
    auto* index = new IdIndex;
    const Entries& values = properties_->entries;
    for (std::size_t at = 0; at < values.size() && at < IdIndex::kAbsent; ++at) {
        const PropertyId id = property_id(values[at].first);
        if (id != PropertyId::Count) {
            index->slot[static_cast<std::size_t>(id)] = static_cast<std::uint8_t>(at);
        }
    }
    IdIndex* expected = nullptr;
    if (table->by_id.compare_exchange_strong(expected, index, std::memory_order_acq_rel)) {
        return index;
    }
    delete index; // lost the race: `expected` is the winner
    return expected;
}

StyleValue ComputedStyle::find(PropertyId property) const {
    const std::string_view name = property_name(property);
    if (name.empty()) {
        return nullptr;
    }
    // A delta of more than 255 entries cannot be indexed by a byte; no style has more than the 161
    // registered longhands, so the branch below is for safety, not for a real case.
    if (properties_ != nullptr && properties_->entries.size() < IdIndex::kAbsent) {
        const std::uint8_t at = id_index()->slot[static_cast<std::size_t>(property)];
        if (at != IdIndex::kAbsent) {
            return &properties_->entries[at].second;
        }
    } else {
        const auto found = lower_bound(name);
        if (found != entries().end() && found->first == name) {
            return &found->second;
        }
    }
    const StyleDefaults* defaults = properties_ != nullptr ? properties_->defaults.get() : nullptr;
    if (defaults == nullptr) {
        return nullptr;
    }
    return defaults->canonical() ? defaults->initial_of(static_cast<std::uint16_t>(property))
                                 : defaults->find(name);
}

bool ComputedStyle::contains(std::string_view property) const {
    // The delta only: `initial`/`unset` leave a property to its default, and a caller asking
    // whether this style *holds* the entry must not see the default as one.
    return contains_normalized(normalize_property(property));
}

StyleValue ComputedStyle::find_normalized(std::string_view normalized) const {
    if (is_custom_name(normalized)) {
        const Entries& block = custom_entries();
        const auto at = lower_bound_in(block, normalized);
        return at != block.end() && at->first == normalized ? &at->second : nullptr;
    }
    const auto found = lower_bound(normalized);
    if (found != entries().end() && found->first == normalized) {
        return &found->second;
    }
    // Not held: the registry default it was computed against, if any.
    return properties_ != nullptr && properties_->defaults != nullptr
               ? properties_->defaults->find(normalized)
               : nullptr;
}

bool ComputedStyle::contains_normalized(std::string_view normalized) const {
    if (is_custom_name(normalized)) {
        const Entries& block = custom_entries();
        const auto at = lower_bound_in(block, normalized);
        return at != block.end() && at->first == normalized;
    }
    const auto found = lower_bound(normalized);
    return found != entries().end() && found->first == normalized;
}

void ComputedStyle::set_normalized(std::string_view normalized, std::string value) {
    if (is_custom_name(normalized)) {
        // No registry default exists for a custom property, so nothing is redundant; but writing
        // the value it already has must not clone a block that is shared with the whole subtree.
        const Entries& block = custom_entries();
        const auto at = lower_bound_in(block, normalized);
        const bool held = at != block.end() && at->first == normalized;
        if (held && at->second == value) {
            return;
        }
        const auto index = at - block.cbegin();
        Entries& mutable_values = mutable_custom();
        if (held) {
            mutable_values[static_cast<std::size_t>(index)].second = std::move(value);
        } else {
            mutable_values.emplace(mutable_values.begin() + index, std::string(normalized),
                                   std::move(value));
        }
        return;
    }
    // The delta never stores a value equal to its default: the effective style is the same either
    // way, and this is what keeps a node's style a handful of entries instead of ~100 (slice F).
    const std::string* fallback = properties_ != nullptr && properties_->defaults != nullptr
                                      ? properties_->defaults->find(normalized)
                                      : nullptr;
    const bool redundant = fallback != nullptr && *fallback == value;
    // Computed styles are mostly built in name order (inherited properties, then the initial
    // values), so appending is the common case.
    const Entries& current = entries();
    if (current.empty() || std::string_view(current.back().first) < normalized) {
        if (!redundant) {
            mutable_entries().emplace_back(std::string(normalized), std::move(value));
        }
        return;
    }
    const auto found = lower_bound(normalized);
    const auto index = found - current.cbegin();
    const bool exists = found != current.end() && found->first == normalized;
    if (redundant) {
        if (exists) {
            Entries& mutable_values = mutable_entries();
            mutable_values.erase(mutable_values.begin() + index);
        }
        return;
    }
    Entries& mutable_values = mutable_entries();
    if (exists) {
        mutable_values[static_cast<std::size_t>(index)].second = std::move(value);
        return;
    }
    mutable_values.emplace(mutable_values.begin() + index, std::string(normalized),
                           std::move(value));
}

void ComputedStyle::merge_missing(const Entries& defaults) {
    // Entries may be shared with another style: move strings out only when this style owns them.
    const bool owned = properties_ != nullptr && properties_.use_count() == 1;
    const Entries& mine_entries = entries();
    Entries merged;
    merged.reserve(mine_entries.size() + defaults.size());
    auto mine = mine_entries.begin();
    const auto take = [&](const Entries::value_type& entry) {
        if (owned) {
            merged.push_back(std::move(const_cast<Entries::value_type&>(entry)));
        } else {
            merged.push_back(entry);
        }
    };
    std::vector<const Entries::value_type*> custom_defaults;
    for (const auto& entry : defaults) {
        if (is_custom_name(entry.first)) {
            custom_defaults.push_back(&entry);
            continue;
        }
        while (mine != mine_entries.end() && mine->first < entry.first) {
            take(*mine++);
        }
        if (mine != mine_entries.end() && mine->first == entry.first) {
            take(*mine++);
        } else {
            merged.push_back(entry);
        }
    }
    for (; mine != mine_entries.end(); ++mine) {
        take(*mine);
    }
    std::shared_ptr<const StyleDefaults> defaults_table =
        properties_ != nullptr ? properties_->defaults : nullptr;
    std::shared_ptr<CustomBlock> custom = properties_ != nullptr ? properties_->custom : nullptr;
    properties_ = std::make_shared<Storage>(std::move(merged));
    properties_->defaults = std::move(defaults_table);
    properties_->custom = std::move(custom);
    for (const Entries::value_type* entry : custom_defaults) {
        if (!contains_normalized(entry->first)) {
            set_normalized(entry->first, entry->second);
        }
    }
}

} // namespace tessera::ui::style

// SPDX-License-Identifier: MIT
//
// The storage behind `ComputedStyle` (issue #735, slices E and F): the sorted raw text delta over
// the registry's shared defaults, the typed delta beside it, the custom-property block shared with
// descendants, copy on write, and the derived-value cache. The text projection of typed entries is
// derived on demand in `computed_style_text.cpp` (ADR-085 slice 7e), never stored.

#include "tessera/ui/style/computed/computed_style.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>

namespace tessera::ui::style {

void ComputedStyle::set(std::string property, std::string value) {
    set_normalized(normalize_property(property), std::move(value));
}

const ComputedStyle::Entries& ComputedStyle::empty_entries() {
    static const Entries kEmpty;
    return kEmpty;
}

struct ComputedStyle::Derived {
    std::atomic<std::uint64_t> digest{0};
    // The paint-only animation overlay (ADR-085 slice 7); shared with the sample that produced it.
    std::shared_ptr<const SampledPaintValues> paint_overlay;
    struct Slot {
        std::atomic<void*> value{nullptr};
        void (*release)(void*) = nullptr; // written once by the thread that stored `value`
    };
    Slot slots[static_cast<std::size_t>(DerivedSlot::Count)];

    ~Derived() {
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

void ComputedStyle::apply_paint_overlay(std::shared_ptr<const SampledPaintValues> values) {
    if (properties_ == nullptr) {
        properties_ = std::make_shared<Storage>();
    } else if (properties_.use_count() > 1) {
        properties_ = clone_storage(*properties_, 0);
    } else {
        delete properties_->derived.exchange(nullptr, std::memory_order_acq_rel);
    }
    auto* fresh = new Derived;
    fresh->paint_overlay = std::move(values);
    if (Derived* existing = properties_->derived.load(std::memory_order_acquire)) {
        delete existing;
    }
    properties_->derived.store(fresh, std::memory_order_release);
}

const SampledPaintValues* ComputedStyle::paint_overlay() const noexcept {
    if (properties_ == nullptr) {
        return nullptr;
    }
    const Derived* table = properties_->derived.load(std::memory_order_acquire);
    return table != nullptr ? table->paint_overlay.get() : nullptr;
}

ComputedStyle::Entries& ComputedStyle::mutable_entries() {
    if (properties_ == nullptr) {
        properties_ = std::make_shared<Storage>();
    } else if (properties_.use_count() > 1) {
        properties_ = clone_storage(*properties_, 0);
    } else {
        delete properties_->derived.exchange(nullptr, std::memory_order_acq_rel); // derived too
    }
    return properties_->raw;
}

std::shared_ptr<ComputedStyle::Storage> ComputedStyle::clone_storage(const Storage& from,
                                                                     std::size_t extra) {
    // The clone is a delta over the same defaults: they are immutable and shared, so the copy keeps
    // the pointer rather than dropping it. The custom block is shared too, not copied: it is
    // immutable while shared, and `mutable_custom` clones it only when a custom property changes.
    auto fresh = std::make_shared<Storage>();
    fresh->raw.reserve(from.raw.size() + extra);
    fresh->raw.assign(from.raw.begin(), from.raw.end());
    fresh->typed = from.typed;
    fresh->typed.reserve(from.typed.size() + extra);
    fresh->custom = from.custom;
    fresh->defaults = from.defaults;
    fresh->typed_tables = from.typed_tables;
    return fresh;
}

ComputedStyle::Entries& ComputedStyle::mutable_custom() {
    (void)mutable_entries(); // unique storage, derived values dropped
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
    properties_->typed.reserve(properties_->typed.size() + count);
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
    // The effective style changed even though the delta did not, so a derived digest or text view
    // is stale.
    delete properties_->derived.exchange(nullptr, std::memory_order_acq_rel);
}

const StyleDefaults* ComputedStyle::defaults() const noexcept {
    return properties_ != nullptr ? properties_->defaults.get() : nullptr;
}

bool ComputedStyle::same_entries(const ComputedStyle& other) const noexcept {
    return properties_ == other.properties_;
}

void ComputedStyle::invalidate_derived() const noexcept {
    if (properties_ != nullptr) {
        delete properties_->derived.exchange(nullptr, std::memory_order_acq_rel);
    }
}

std::string normalize_property(std::string_view property) {
    if (property.size() >= 2 && property[0] == '-' && property[1] == '-') {
        return std::string(property);
    }
    std::string result(property);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

} // namespace tessera::ui::style

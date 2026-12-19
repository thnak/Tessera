// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/foundation/value/value_fwd.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>

namespace tessera::ui::style {

// The registry's initial values, shared by every computed style it computes (issue #735, slices E
// and F).
//
// Slice F: a computed style stores only the entries that differ from this table, so a node's style
// is a handful of entries instead of ~100 and the style tree's memo holds kilobytes instead of
// megabytes. Slice E: every registered longhand gets a stable small id, so reading a default is one
// id-indexed array read instead of a binary search over the whole style with a `memcmp` per step -
// which `perf` put at 53% of a size-change frame.
//
// ADR-085 slice 7d: the table stores no strings. Names and text initials are the canonical
// `property_list.def` literals, the id is the `PropertyId` compiled from the same list, and the
// typed initials are parsed once from those literals when the table is built. The table is
// immutable and held by `shared_ptr`, so a style can outlive the registry that computed it (the
// style tree's memo keeps styles across frames).
class StyleDefaults {
public:
    StyleDefaults();
    ~StyleDefaults();
    StyleDefaults(const StyleDefaults&) = delete;
    StyleDefaults& operator=(const StyleDefaults&) = delete;

    // The initial value of `name`, or nullptr when the property has none: absent until declared
    // (the animation and transition names), or not a registered longhand at all (a custom
    // property).
    [[nodiscard]] StyleValue find(std::string_view name) const;

    // The stable small id of a registered longhand, or `kNoId`. Ids are the `PropertyId` values,
    // sorted by name, so a reader that holds one never compares strings again.
    [[nodiscard]] std::uint16_t id(std::string_view name) const;
    [[nodiscard]] std::string_view name_of(std::uint16_t id) const;
    [[nodiscard]] StyleValue initial_of(std::uint16_t id) const;

    // The typed form of the initial value (ADR-085 slice 4), parsed once when the registry's table
    // is built: `typed_initial_of` returns the stored eight-byte value (its keyword/colour payload
    // indexes `typed_tables()`), or null when the property is absent or its initial is a hole.
    [[nodiscard]] const ComputedValue* typed_initial_of(std::uint16_t id) const noexcept;
    [[nodiscard]] const TypedTables& typed_tables() const noexcept {
        return *typed_tables_;
    }
    [[nodiscard]] const ComputedValue* typed_initial_for(PropertyId property) const noexcept {
        return typed_initial_of(static_cast<std::uint16_t>(property));
    }

    // How many longhands carry an initial value: the size of the effective style a delta expands
    // to.
    [[nodiscard]] std::size_t size() const noexcept {
        return kPropertyCount;
    }

    static constexpr std::uint16_t kNoId = 0xFFFFU;

    // A memo for the layout digest's base (the digest of the defaults' own layout values, computed
    // in layout_digest.cpp): every style over this table folds it in, so it is worth one load
    // rather than 85 lookups per style. Zero means "not computed yet"; the table is immutable, so
    // the value never goes stale.
    [[nodiscard]] std::uint64_t cached_layout_base() const noexcept {
        return layout_base_.load(std::memory_order_relaxed);
    }
    void cache_layout_base(std::uint64_t value) const noexcept {
        layout_base_.store(value == 0 ? 1 : value, std::memory_order_relaxed);
    }

private:
    // The initial values' scalar typed forms (ADR-085 slice 4), indexed by `PropertyId`: defaults
    // themselves are parsed once here, so consumers of an undeclared property do not parse its
    // text per read.
    // Behind a pointer so this header, which every style consumer includes, does not pull in the
    // aggregate value types the tables hold by value.
    std::unique_ptr<TypedTables> typed_tables_;
    std::array<ComputedValue, kPropertyCount> typed_initials_{};
    mutable std::atomic<std::uint64_t> layout_base_{0};
};

} // namespace tessera::ui::style

// SPDX-License-Identifier: MIT
//
// Shares the storage of computed styles that are equal (docs/design/performance-findings.md 3.4c).
// Thousands of siblings of one class under one parent resolve to the very same delta, and each used
// to own a copy: at 12 000 nodes the per-node styles were 55 percent of the peak heap. Sharing is
// invisible to readers because `ComputedStyle` is copy-on-write: the first mutation of a shared
// style clones it.
//
// The table holds weak references only, so a style nobody uses is freed as before and an interned
// style is never kept alive by the table. Lookups verify equality, so a style that was mutated in
// place after it was interned (its sole holder may do that) costs a missed share, never a wrong
// one.

#pragma once

#include "tessera/ui/style/properties/cascade.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace tessera::ui::style {

class StyleInterner {
public:
    // Returns `style` itself, or a style with the same effective content that shares storage with
    // an earlier one.
    [[nodiscard]] ComputedStyle intern(ComputedStyle style);

    // Distinct live-or-expired entries the table holds; for tests and diagnostics.
    [[nodiscard]] std::size_t size() const;

private:
    // The hash of the delta and of the defaults it is over (by identity: they are shared).
    [[nodiscard]] static std::uint64_t hash_of(const ComputedStyle& style);
    [[nodiscard]] static bool same_custom(const ComputedStyle::Storage& left,
                                          const ComputedStyle::Storage& right);

    mutable std::mutex mutex_;
    std::unordered_multimap<std::uint64_t, std::weak_ptr<void>> table_;
    // Expired entries are swept when the table doubles past this, so the cost stays amortized.
    std::size_t sweep_at_ = 1024;
};

} // namespace tessera::ui::style

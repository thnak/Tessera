// SPDX-License-Identifier: MIT
//
// Remembers the computed style a stylesheet produced for a set of matched rules over a parent
// style (docs/design/performance-findings.md 3.4g). A computed style is a function of the parent
// style, the declarations of the rules that matched and the environment, so two nodes that match
// the same rules at the same specificity under the same parent style resolve to the same result:
// thousands of siblings of one class do, and each used to rebuild the cascade table and merge it
// again. The memo keys on the parent's storage identity (which `StyleInterner` makes equal for
// equal styles) and the matched rule list, so a hit skips the cascade and the merge entirely.
//
// One memo belongs to one stylesheet: it keys on rule indices, so a copy starts empty rather than
// sharing entries with a sheet that may diverge, and the owner clears it when its rules or its
// environment change.

#pragma once

#include "tessera/ui/style/properties/cascade.hpp"
#include "tessera/ui/style/selector/selector.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace tessera::ui::style {

class MatchedStyleMemo {
public:
    struct Item {
        std::uint32_t rule = 0;
        Specificity specificity;
        bool operator==(const Item&) const = default;
    };

    MatchedStyleMemo();
    ~MatchedStyleMemo();
    MatchedStyleMemo(const MatchedStyleMemo&);            // a fresh, empty memo
    MatchedStyleMemo& operator=(const MatchedStyleMemo&); // empties this one
    MatchedStyleMemo(MatchedStyleMemo&&) noexcept;
    MatchedStyleMemo& operator=(MatchedStyleMemo&&) noexcept;

    // The remembered result for this parent and matched list, or nullptr. Valid until the next
    // `store` or `clear`.
    [[nodiscard]] const ComputedStyle* find(const ComputedStyle* parent,
                                            std::span<const Item> items) const;
    void store(const ComputedStyle* parent, std::span<const Item> items,
               const ComputedStyle& result);
    void clear();
    [[nodiscard]] std::size_t size() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::ui::style

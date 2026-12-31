// SPDX-License-Identifier: MIT
//
// The automatic minimum size of flex row items (CSS Flexbox 1 section 4.5): an item with
// `min-width` unset and `overflow: visible` does not get narrower than its min-content width, so a
// squeezed button keeps its words whole.

#include "context/flex_internal.hpp"
#include "context/min_content.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::layout::ctx::flex_detail {

using namespace style_math;

bool has_row_automatic_minimum(const LayoutNode& child) noexcept {
    // A table applies its own minimum.
    return child.style.overflow == Overflow::Visible && !child.style.min_width.is_defined() &&
           child.kind != ContextKind::Table;
}

float row_automatic_minimum(LayoutTree& tree, LayoutNode& child, float inner_width) {
    float floor = min_content_width(tree, child);
    const float specified =
        resolved_dimension(child.style, Dimension::Width, inner_width, inner_width);
    if (is_defined(specified)) {
        floor = std::min(floor, specified);
    }
    const float maximum =
        resolved_max_dimension(child.style, Dimension::Width, inner_width, inner_width);
    return is_defined(maximum) ? std::min(floor, maximum) : floor;
}

namespace {

// Below this an item counts as not violating its minimum; float noise of the distribution.
constexpr float kSlack = 0.01f;

// Whether any item of the line can end up below its minimum: an overflowing line shrinks them, and
// a basis that does not come from the content (`flex: 1`, `flex-basis`) can start below it.
bool can_violate(const LayoutNode& node, float free_space) noexcept {
    if (free_space < 0.0f) {
        return true;
    }
    return std::any_of(node.line.begin(), node.line.end(), [](const LayoutNode* child) {
        return child->style.flex_basis.is_defined() || child->computed_flex_basis == 0.0f;
    });
}

} // namespace

bool row_minimum_still_met(LayoutTree& tree, LayoutNode& child, float owner_width) {
    if (!has_row_automatic_minimum(child)) {
        return true;
    }
    // A frozen item may have become narrower than its old minimum: distribute again.
    return !child.flex_frozen() &&
           row_automatic_minimum(tree, child, owner_width) <= child.layout.size.width + kSlack;
}

// CSS Flexbox 9.7 restricted to the minimum: items whose share would fall below it are frozen at
// it and the free space is shared again among the rest. The distribution passes then skip them.
float freeze_automatic_minimums(LayoutTree& tree, LayoutNode& node, FlexLine& line,
                                FlexDirection main_axis, float owner_width,
                                float main_axis_owner_size, float inner_width, bool definite_main) {
    float free_space = line.layout.remaining_free_space;
    if (!is_row(main_axis) || !is_defined(free_space) || !can_violate(node, free_space)) {
        return 0.0f;
    }
    const auto basis_of = [&](const LayoutNode& child) {
        return bound_axis_within_min_and_max(child.style, Dimension::Width,
                                             child.computed_flex_basis, main_axis_owner_size,
                                             owner_width);
    };
    if (!definite_main) {
        // The container takes its size from the items: there is no space to share, an item only
        // grows up to its minimum.
        float grown = 0.0f;
        for (LayoutNode* const child : node.line) {
            if (has_row_automatic_minimum(*child)) {
                const float floor = row_automatic_minimum(tree, *child, inner_width);
                if (basis_of(*child) < floor - kSlack) {
                    child->set_flex_frozen(true);
                    grown += floor - basis_of(*child);
                }
            }
        }
        return grown;
    }
    float grow_total = 0.0f;
    float shrink_total = 0.0f;
    const auto total_factors = [&]() {
        grow_total = 0.0f;
        shrink_total = 0.0f;
        for (const LayoutNode* const child : node.line) {
            if (!child->flex_frozen() && is_node_flexible(*child)) {
                grow_total += resolve_flex_grow(*child);
                shrink_total -= resolve_flex_shrink(*child) * child->computed_flex_basis;
            }
        }
        if (grow_total > 0.0f && grow_total < 1.0f) {
            grow_total = 1.0f;
        }
    };
    total_factors();
    bool froze = true;
    bool any = false;
    while (froze) {
        froze = false;
        float taken = 0.0f;
        for (LayoutNode* const child : node.line) {
            if (child->flex_frozen() || !has_row_automatic_minimum(*child)) {
                continue;
            }
            const float basis = basis_of(*child);
            float target = basis;
            if (free_space > 0.0f && grow_total > 0.0f) {
                target += free_space * resolve_flex_grow(*child) / grow_total;
            } else if (free_space < 0.0f && shrink_total != 0.0f) {
                target += free_space * -resolve_flex_shrink(*child) * child->computed_flex_basis /
                          shrink_total;
            }
            const float floor = row_automatic_minimum(tree, *child, inner_width);
            if (target < floor - kSlack) {
                child->set_flex_frozen(true);
                taken += floor - basis;
                froze = true;
                any = true;
            }
        }
        free_space -= taken;
        total_factors();
    }
    if (any) {
        line.layout.remaining_free_space = free_space;
        line.layout.total_flex_grow_factors = grow_total;
        line.layout.total_flex_shrink_scaled_factors = shrink_total;
    }
    return 0.0f;
}

} // namespace tessera::ui::layout::ctx::flex_detail

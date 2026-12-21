// SPDX-License-Identifier: MIT
//
// Dormant subtrees (ADR-087): the size a parked node keeps, and the scroll anchoring of a wake. See
// include/tessera/ui/dormancy.hpp.

#include "dormancy_internal.hpp"
#include "tessera/ui/dormancy.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <string>
#include <vector>

namespace tessera::ui::frame {

using detail::fixed_height;
using detail::intrinsic_height;
using detail::kEstimatedRowHeight;
using detail::Mode;
using detail::mode_of;

float Dormancy::placeholder_height(const style::ComputedStyle& style) const {
    float height = intrinsic_height(style);
    if (height > 0.0f || mode_of(style) != Mode::Auto) {
        return height;
    }
    height = fixed_height(style);
    if (height > 0.0f) {
        return height;
    }
    const auto learned = learned_.find(style.identity().get());
    return learned != learned_.end() ? learned->second : kEstimatedRowHeight;
}

void Dormancy::learn(const style::ComputedStyle& style, float height) {
    if (height <= 0.0f || mode_of(style) != Mode::Auto) {
        return;
    }
    if (learned_.size() >= 256) {
        learned_.clear();
    }
    learned_[style.identity().get()] = height;
}

void Dormancy::shape_style(const Node& node, style::ComputedStyle& style) {
    float height = 0.0f;
    const auto found = entries_.find(&node);
    if (found != entries_.end() && found->second.serial == node.serial() &&
        found->second.height > 0.0f) {
        height = found->second.height;
    } else {
        height = placeholder_height(style);
    }
    const ShapeKey key{style.identity().get(), std::bit_cast<std::uint32_t>(height)};
    if (const auto cached = shapes_.find(key); cached != shapes_.end()) {
        style = cached->second;
        return;
    }
    if (shapes_.size() >= 256) {
        shapes_.clear();
    }
    style::ComputedStyle shaped = style;
    shaped.set("box-sizing", "border-box");
    shaped.set("height", std::to_string(static_cast<int>(std::lround(height))) + "px");
    shapes_.emplace(key, shaped);
    style = std::move(shaped);
}

namespace {

struct Anchored {
    Node* scroller = nullptr;
    float top = 0.0f; // content-space top of the row in its scroller, after the wake's layout
    float placeholder = 0.0f;
    float height = 0.0f; // what it measured
};

// The nearest ancestor that scrolls vertically, and the row's content-space top in it. The sum of
// the boxes' offsets is the walk's own origin rule (`Walk::visit`), so it agrees with what decided
// the wake.
Node* scroller_of(const Node& node, float& top) {
    top = node.bounds().y;
    for (Node* at = node.parent(); at != nullptr; at = at->parent()) {
        if (at->scrollable_y()) {
            return at;
        }
        top += at->bounds().y;
    }
    return nullptr;
}

} // namespace

std::size_t Dormancy::anchor_woken() {
    std::vector<Anchored> rows;
    rows.reserve(woken_.size());
    for (const Woken& woken : woken_) {
        const float measured = woken.node->bounds().height;
        if (woken.node->parked() || measured <= 0.0f) {
            continue;
        }
        Anchored row;
        row.scroller = scroller_of(*woken.node, row.top);
        row.placeholder = woken.height;
        row.height = measured;
        if (row.scroller != nullptr) {
            rows.push_back(row);
        }
    }
    woken_.clear();
    std::sort(rows.begin(), rows.end(), [](const Anchored& a, const Anchored& b) {
        return a.scroller != b.scroller ? a.scroller < b.scroller : a.top < b.top;
    });
    std::size_t moved = 0;
    for (std::size_t first = 0; first < rows.size();) {
        Node& scroller = *rows[first].scroller;
        const float offset = scroller.scroll_y();
        std::size_t last = first;
        while (last < rows.size() && rows[last].scroller == &scroller) {
            ++last;
        }
        // With `overflow-anchor: auto` (#1861) the layout apply already kept the first row in view
        // where it was, rows woken above it included; shifting again would count each wake twice.
        if (scroller.overflow_anchor() != OverflowAnchor::None) {
            first = last;
            continue;
        }
        // Going down the scroller: `before` is what the rows above this one gained, so `top -
        // before` is where the row started when the wake began. A row that ended at or above the
        // offset then moves everything in view by its difference.
        float before = 0.0f;
        float shift = 0.0f;
        for (std::size_t at = first; at < last; ++at) {
            const Anchored& row = rows[at];
            const float delta = row.height - row.placeholder;
            if (row.top - before + row.placeholder <= offset + 0.5f) {
                shift += delta;
            }
            before += delta;
        }
        first = last;
        if (std::fabs(shift) > 0.01f &&
            scroller.set_scroll_offset(scroller.scroll_x(), offset + shift)) {
            ++moved;
        }
    }
    return moved;
}

} // namespace tessera::ui::frame

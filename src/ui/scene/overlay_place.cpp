// SPDX-License-Identifier: MIT

// Positioning of overlay content against its anchor (docs/specs/overlays-and-layers-v1.md
// section 3, issue #302) plus the stable-id anchor and spotlight decorations (issue #1616). Runs
// after layout, once per frame.

#include "overlay_entry.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace tessera::ui {

namespace {

using overlay_detail::find_node;
using rendering::rhi::Rect;
using style::ComputedValue;
using style::PropertyId;

// Offsets closer than this are the same position: it keeps a settled overlay from rewriting its
// inline style, and so from asking for layout, every frame.
constexpr float kMovedPixels = 0.005f;

Rect sanitized(Rect rect) noexcept {
    rect.width = std::max(0.0f, rect.width);
    rect.height = std::max(0.0f, rect.height);
    return rect;
}

Rect expand_rect(Rect rect, float padding) noexcept {
    return {rect.x - padding, rect.y - padding, rect.width + 2.0f * padding,
            rect.height + 2.0f * padding};
}

Rect intersection(Rect a, Rect b) noexcept {
    const float left = std::max(a.x, b.x);
    const float top = std::max(a.y, b.y);
    const float right = std::min(a.x + a.width, b.x + b.width);
    const float bottom = std::min(a.y + a.height, b.y + b.height);
    return {left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top)};
}

// The four strips around `hole` inside `window`: top, bottom, left, right. An empty hole is the
// full-window scrim in the top strip.
std::array<Rect, 4> cutout_strips(Rect hole, Rect window) noexcept {
    if (!(hole.width > 0.0f) || !(hole.height > 0.0f)) {
        return {window, Rect{}, Rect{}, Rect{}};
    }
    const float window_right = window.x + window.width;
    const float window_bottom = window.y + window.height;
    const float hole_right = hole.x + hole.width;
    const float hole_bottom = hole.y + hole.height;
    return {
        Rect{window.x, window.y, window.width, std::max(0.0f, hole.y - window.y)},
        Rect{window.x, hole_bottom, window.width, std::max(0.0f, window_bottom - hole_bottom)},
        Rect{window.x, hole.y, std::max(0.0f, hole.x - window.x), hole.height},
        Rect{hole_right, hole.y, std::max(0.0f, window_right - hole_right), hole.height},
    };
}

bool moved_rect(Rect a, Rect b) noexcept {
    return std::fabs(a.x - b.x) >= kMovedPixels || std::fabs(a.y - b.y) >= kMovedPixels ||
           std::fabs(a.width - b.width) >= kMovedPixels ||
           std::fabs(a.height - b.height) >= kMovedPixels;
}

void set_rect(Node& node, const Rect& rect) {
    node.set_inline_style(PropertyId::Left, ComputedValue::px(rect.x));
    node.set_inline_style(PropertyId::Top, ComputedValue::px(rect.y));
    node.set_inline_style(PropertyId::Width, ComputedValue::px(rect.width));
    node.set_inline_style(PropertyId::Height, ComputedValue::px(rect.height));
}

void apply_spotlight(OverlayHost::Entry& entry, const Rect& expanded, bool has_anchor, Rect window,
                     OverlayHost::PlaceResult& result) {
    if (entry.ring != nullptr) {
        if (entry.ring_shown != has_anchor) {
            entry.ring_shown = has_anchor;
            entry.ring->set_inline_style(
                PropertyId::Display, style::inline_keyword_value(has_anchor ? "block" : "none"));
            result.moved = true;
        }
        const Rect ring = has_anchor ? expanded : Rect{};
        if (moved_rect(entry.ring_rect, ring)) {
            entry.ring_rect = ring;
            set_rect(*entry.ring, ring);
            result.moved = true;
        }
    }
    if (entry.scrim == nullptr || !entry.spec.spotlight.cutout) {
        return;
    }
    const std::array<Rect, 4> strips =
        cutout_strips(has_anchor ? intersection(expanded, window) : Rect{}, window);
    for (std::size_t index = 0; index < strips.size(); ++index) {
        if (entry.strips[index] == nullptr ||
            !moved_rect(entry.strip_rects[index], strips[index])) {
            continue;
        }
        entry.strip_rects[index] = strips[index];
        set_rect(*entry.strips[index], strips[index]);
        result.moved = true;
    }
}

} // namespace

bool OverlayHost::has_placed() const {
    return std::ranges::any_of(entries_, [](const auto& entry) {
        return entry->state == Entry::State::Open && !entry->closing &&
               (entry->spec.placement || !entry->spec.anchor_id.empty() ||
                entry->spec.spotlight.ring || entry->spec.spotlight.cutout);
    });
}

bool OverlayHost::set_anchor_id(OverlayHandle handle, std::string_view anchor_id) {
    Entry* entry = find(handle);
    if (entry == nullptr || entry->closing) {
        return false;
    }
    entry->spec.anchor_id.assign(anchor_id);
    return true;
}

OverlayHost::PlaceResult OverlayHost::place(const rendering::rhi::Rect& viewport, bool rtl) {
    PlaceResult result;
    const Rect root_bounds = root_.world_bounds();
    const Rect window =
        root_bounds.width > 0.0f && root_bounds.height > 0.0f ? root_bounds : viewport;
    for (const auto& owned : entries_) {
        Entry& entry = *owned;
        if (entry.state != Entry::State::Open || entry.closing || entry.content == nullptr) {
            continue;
        }
        const bool by_id = !entry.spec.anchor_id.empty();
        if (!entry.spec.placement && !by_id) {
            // No anchor or placement: keep the layer's default content layout, but a spotlight
            // still needs its hidden ring and full-window cutout scrim sized (issue #1616).
            if (entry.spec.spotlight.ring || entry.spec.spotlight.cutout) {
                apply_spotlight(entry, Rect{}, false, window, result);
            }
            continue;
        }
        const OverlayPlacement want = entry.spec.placement.value_or(OverlayPlacement{});
        PlacementInput input;
        input.placement = want;
        input.viewport = viewport;
        input.rtl = rtl;
        enum class Resolved : std::uint8_t { Window, Present, Missing };
        Resolved resolved = Resolved::Window;
        Rect anchor_rect{};
        if (by_id) {
            if (Node* const node =
                    overlay_detail::find_anchor(root_, layers_, entry.spec.anchor_id)) {
                resolved = Resolved::Present;
                anchor_rect = node->world_bounds();
            } else {
                resolved = Resolved::Missing;
            }
        } else {
            switch (want.anchor.kind) {
            case OverlayAnchor::Kind::Window:
                resolved = Resolved::Window;
                break;
            case OverlayAnchor::Kind::Rect:
                resolved = Resolved::Present;
                anchor_rect = want.anchor.rect;
                break;
            case OverlayAnchor::Kind::Node: {
                const Node* anchor = find_node(root_, want.anchor.node);
                if (anchor == nullptr) {
                    resolved = Resolved::Missing;
                } else {
                    resolved = Resolved::Present;
                    anchor_rect = anchor->world_bounds();
                }
                break;
            }
            }
        }
        if (resolved == Resolved::Missing) {
            if (entry.spec.missing_anchor == OverlayMissingAnchor::Close) {
                entry.closing = true;
                result.closed = true;
                continue;
            }
            // Keep the caller (Tour FR5): centre the content in the viewport and drop the ring and
            // cutout while the stable-id target is gone.
            input.anchor_is_window = true;
            input.placement.side = OverlaySide::Center;
            input.placement.align = OverlayAlign::Center;
            input.placement.flip = false;
        } else if (resolved == Resolved::Window) {
            input.anchor_is_window = true;
        } else {
            input.anchor = anchor_rect;
        }
        const Rect content_size = entry.content->world_bounds();
        input.width = content_size.width;
        input.height = content_size.height;
        const PlacementResult placed = compute_placement(input);
        // The wrapper sits at the window origin, so window coordinates are the inline offsets, and
        // a laid-out content box already reports where the last offsets put it.
        const Rect current = entry.content->bounds();
        if (!entry.placed || std::fabs(placed.rect.x - current.x) >= kMovedPixels ||
            std::fabs(placed.rect.y - current.y) >= kMovedPixels) {
            entry.placed = true;
            entry.content->set_inline_style(PropertyId::Left, ComputedValue::px(placed.rect.x));
            entry.content->set_inline_style(PropertyId::Top, ComputedValue::px(placed.rect.y));
            result.moved = true;
        }
        if (entry.spec.spotlight.ring || entry.spec.spotlight.cutout) {
            const float raw_padding = entry.spec.spotlight.padding;
            const float padding = std::isfinite(raw_padding) ? std::max(0.0f, raw_padding) : 0.0f;
            const bool has_anchor = resolved == Resolved::Present;
            apply_spotlight(entry,
                            has_anchor ? expand_rect(sanitized(anchor_rect), padding) : Rect{},
                            has_anchor, window, result);
        }
    }
    return result;
}

} // namespace tessera::ui

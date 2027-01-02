// SPDX-License-Identifier: MIT

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// The geometry half of one scene node's scroll state: the content size, the scrollport insets, the
// clamped offset and the smooth-scroll target. Extracted from `ui::Node`
// (docs/architecture/god-type-audit-v1.md section 3.1, slice 2) so a scroll-feature change starts
// in its own header.
//
// What is deliberately NOT here:
//   * the scroll *policy* (which gesture moves a container, what a wheel delta becomes, when a
//     smooth scroll ticks) lives in `src/ui/scene/scroll*.cpp`;
//   * the scroll configuration - the scrollable axes and the resolved `scroll-behavior` /
//     `overscroll-*` enums - which is `NodeScrollStyle`, one byte on the node's first cache line.
//
// Keeping those two out is what holds the type to twelve floats. The flags byte used to live here,
// which made this type 44 bytes with 3 bytes of tail padding, and that padding alone pushed
// `ui::Node` from 320 to 328 - the exact growth `kNodeSizeBudget` and the `sizeof_node` budget row
// exist to catch. The clamp therefore takes the two scrollable axes as arguments instead of reading
// them from state this type would have to carry.
namespace tessera::ui {

// One in-flight double-tap zoom animation (docs/specs/scroll-and-gestures-v1.md section 5.4,
// issue #1861). The content point under the tap is stored when the animation starts, so every step
// derives its offset from that same point instead of re-anchoring from the previous frame: a
// sequence of zoom levels produces exactly the offsets a single `scroll_zoom_about` would at the
// end, with no drift from repeated clamping at an edge. `duration` 0 (or `elapsed >= duration`)
// means nothing is animating.
struct ScrollZoomAnimation {
    float from_zoom = 1.0f;
    float to_zoom = 1.0f;
    float focus_x = 0.0f;
    float focus_y = 0.0f;
    float content_x = 0.0f;
    float content_y = 0.0f;
    float elapsed = 0.0f;
    float duration = 0.0f;

    [[nodiscard]] bool active() const noexcept {
        return duration > 0.0f && elapsed < duration;
    }
    [[nodiscard]] friend bool operator==(const ScrollZoomAnimation&,
                                         const ScrollZoomAnimation&) = default;
};

// Built-in pinch zoom state of one `Scroll` container (docs/specs/scroll-and-gestures-v1.md
// section 5.4, issue #1861). The slot is allocated only for a container that opts in with
// `zoomable`, so every other node answers from the shared default (scale 1, not zoomable) and pays
// no cache line. `NodeScroll` keeps the clamped offset; the scale, its limits and the double-tap
// animation live here.
//
// Allowed scale range. The absolute floor keeps the content transform invertible (hit testing and
// focal-point maths divide by the scale); the ceiling is a sanity bound, not a usability limit.
// The defaults are what `zoomable` starts with and what an invalid literal falls back to.
inline constexpr float kScrollZoomMinScale = 0.1f;
inline constexpr float kScrollZoomMaxScale = 64.0f;
inline constexpr float kScrollZoomDefaultMin = 1.0f;
inline constexpr float kScrollZoomDefaultMax = 4.0f;

class NodeZoom {
public:
    [[nodiscard]] bool zoomable() const noexcept {
        return enabled_;
    }
    [[nodiscard]] float zoom() const noexcept {
        return zoom_;
    }
    [[nodiscard]] float min_zoom() const noexcept {
        return min_zoom_;
    }
    [[nodiscard]] float max_zoom() const noexcept {
        return max_zoom_;
    }

    // The double-tap animation in flight, or an inactive default. A store that would leave the
    // default answers false without allocating the slot.
    [[nodiscard]] const ScrollZoomAnimation& animation() const noexcept {
        return animation_;
    }
    bool set_animation(const ScrollZoomAnimation& animation) noexcept {
        // This is a public store (NodeScrollApi), so a non-finite value falls back to the inactive
        // default instead of poisoning every subsequent step.
        const bool finite =
            std::isfinite(animation.from_zoom) && std::isfinite(animation.to_zoom) &&
            std::isfinite(animation.focus_x) && std::isfinite(animation.focus_y) &&
            std::isfinite(animation.content_x) && std::isfinite(animation.content_y) &&
            std::isfinite(animation.elapsed) && std::isfinite(animation.duration);
        const ScrollZoomAnimation next = finite ? animation : ScrollZoomAnimation{};
        if (next == animation_) {
            return false;
        }
        animation_ = next;
        return true;
    }

    // Enables or disables the built-in zoom. Disabling resets the stored scale to 1 because a
    // non-zoomable container never paints or hit-tests a scaled content transform, and drops any
    // double-tap animation so a re-enable starts from rest.
    bool set_zoomable(bool on) noexcept {
        const bool changed =
            enabled_ != on || (!on && zoom_ != 1.0f) || (!on && animation_.active());
        enabled_ = on;
        if (!on) {
            zoom_ = 1.0f;
            animation_ = ScrollZoomAnimation{};
        }
        return changed;
    }

    // Stores the allowed range. Non-finite and non-positive inputs fall back to the defaults; the
    // pair is ordered so `min <= max` always holds, and the current scale is clamped into it.
    bool set_limits(float min_zoom, float max_zoom) noexcept {
        const float next_min = sanitize(min_zoom, kScrollZoomDefaultMin);
        const float next_max = sanitize(max_zoom, kScrollZoomDefaultMax);
        const float lo = std::min(next_min, next_max);
        const float hi = std::max(next_min, next_max);
        if (lo == min_zoom_ && hi == max_zoom_) {
            return false;
        }
        min_zoom_ = lo;
        max_zoom_ = hi;
        zoom_ = std::clamp(zoom_, min_zoom_, max_zoom_);
        return true;
    }

    // Stores a scale clamped into the current limits. A request on a container that is not zoomable
    // is ignored, so only the opt-in element ever scales.
    bool set_zoom(float zoom) noexcept {
        if (!enabled_) {
            return false;
        }
        const float next = std::clamp(std::isfinite(zoom) ? zoom : zoom_, min_zoom_, max_zoom_);
        if (next == zoom_) {
            return false;
        }
        zoom_ = next;
        return true;
    }

private:
    static float sanitize(float value, float fallback) noexcept {
        return std::isfinite(value) && value > 0.0f
                   ? std::clamp(value, kScrollZoomMinScale, kScrollZoomMaxScale)
                   : fallback;
    }

    float zoom_ = 1.0f;
    float min_zoom_ = kScrollZoomDefaultMin;
    float max_zoom_ = kScrollZoomDefaultMax;
    ScrollZoomAnimation animation_;
    bool enabled_ = false;
};

static_assert(sizeof(NodeZoom) <= 64, "the zoom slot fits one cache line");

// Counts every accepted scroll-offset change of any node, process-wide. A consumer that only cares
// whether some scroller moved since its last look (the dormancy walk decides parking from scroll
// positions) compares it against the value it saw, instead of treating every Paint mark as a
// possible scroll. A change in another window only costs the other consumer one extra pass.
[[nodiscard]] std::uint64_t scroll_offset_epoch() noexcept;

// Counts every event that can start scroll motion or a scrollbar fade: a smooth-scroll target set,
// a thumb shown or pinned. The frame loop walks the tree to step those only while something is
// active or this value moved since its last walk, so a settled scene costs no per-frame scene walk.
// Stepping a motion or a fade down never raises it.
[[nodiscard]] std::uint64_t scroll_activity_epoch() noexcept;

class NodeScroll {
public:
    void set_content_size(float width, float height);
    [[nodiscard]] float content_width() const {
        return content_width_;
    }
    [[nodiscard]] float content_height() const {
        return content_height_;
    }

    [[nodiscard]] float scroll_x() const {
        return scroll_x_;
    }
    [[nodiscard]] float scroll_y() const {
        return scroll_y_;
    }

    // Scrollport insets: how far the visible scrollport is inset from the border box on each side.
    // The clamp viewport is `box - insets`, hit testing clips the subtree to the inset box, and the
    // paint pass clips a scroll container to it when any inset is non-zero (otherwise it falls back
    // to the style-derived padding box). A caller that owns the computed style sets these to the
    // painted border widths so clamping, painting and hit testing agree on a bordered container.
    // All zero by default (the border box); negative/non-finite values sanitize to 0.
    // Returns true when a stored inset changed.
    bool set_scrollport_insets(float left, float top, float right, float bottom, float box_width,
                               float box_height);
    // Re-clamps the stored insets to a box that changed size, without reporting a change: the box
    // setter already raised the paint damage for its own move.
    void reclamp_insets(float box_width, float box_height);
    [[nodiscard]] float scrollport_left() const {
        return scrollport_left_;
    }
    [[nodiscard]] float scrollport_top() const {
        return scrollport_top_;
    }
    [[nodiscard]] float scrollport_right() const {
        return scrollport_right_;
    }
    [[nodiscard]] float scrollport_bottom() const {
        return scrollport_bottom_;
    }
    [[nodiscard]] bool has_scrollport_insets() const {
        return scrollport_left_ > 0.0f || scrollport_top_ > 0.0f || scrollport_right_ > 0.0f ||
               scrollport_bottom_ > 0.0f;
    }

    // Clamps to [0, max(0, content * content_scale - viewport)] per axis and returns whether the
    // offset changed. An axis that is not scrollable clamps to 0 and never moves, which is why the
    // caller passes the two flags explicitly. `content_scale` is the built-in pinch-zoom scale
    // (1 = unscaled); the offset is in painted pixels, so the scaled content sets the range.
    bool set_scroll_offset(float x, float y, float box_width, float box_height, bool scrollable_x,
                           bool scrollable_y, float content_scale = 1.0f);

    // Smooth programmatic scroll state (scroll-behavior: smooth). `scroll.cpp` owns the policy and
    // the fixed-step advance; the target is a plain offset so retargeting never jumps. Whether a
    // target is active is one bit of `NodeHints` (`scroll_animation_active`), not a separate field
    // here: a bool would be the same padding problem as the flags byte above.
    // `budget` is the seconds left before a wheel move must end (0 = a programmatic move with no
    // bound), which is how it finishes within its cap however far it was asked to travel
    // (interaction-defaults-v1 section 7.2). The lead is the wheel move's intermediate point.
    void set_animation_target(float x, float y, float budget = 0.0f);
    void set_animation_lead(float x, float y) {
        lead_x_ = x;
        lead_y_ = y;
    }
    [[nodiscard]] float animation_lead_x() const {
        return lead_x_;
    }
    [[nodiscard]] float animation_lead_y() const {
        return lead_y_;
    }
    // Resets the stored target to the current offset; the owner clears its own active flag.
    void clear_animation();
    [[nodiscard]] float animation_target_x() const {
        return animation_target_x_;
    }
    [[nodiscard]] float animation_target_y() const {
        return animation_target_y_;
    }
    [[nodiscard]] float animation_budget() const {
        return animation_budget_;
    }

    // Overlay scrollbar state (interaction-defaults-v1 section 7.4): the thumb's opacity (1 shown,
    // 0 hidden), the seconds it stays fully shown before it fades, and whether the pointer holds it
    // (over the track or dragging the thumb), which suspends the countdown. `scrollbar.cpp` owns
    // the policy; this is only the storage.
    void set_scrollbar(float alpha, float hold, bool held);
    [[nodiscard]] float scrollbar_alpha() const {
        return bar_alpha_;
    }
    [[nodiscard]] float scrollbar_hold() const {
        return bar_hold_;
    }
    [[nodiscard]] bool scrollbar_held() const {
        return bar_held_;
    }

    // CSS Scroll Anchoring 1 (`overflow-anchor`, issue #1861). The layout apply consults this after
    // writing a scroll container's children: while enabled (the initial `auto`) it restores the
    // anchor child's visual position when content above it moved. Stored here rather than in the
    // packed style byte because that byte has no free bit; it is one bool in this slot's padding.
    [[nodiscard]] bool anchoring_disabled() const noexcept {
        return anchor_disabled_;
    }
    void set_anchoring_disabled(bool disabled) noexcept {
        anchor_disabled_ = disabled;
    }

    // The axes that CSS `overflow: auto|scroll` turned on, so a later style can turn off what it
    // set and nothing else.
    [[nodiscard]] bool css_scroll_x() const noexcept {
        return css_scroll_x_;
    }
    [[nodiscard]] bool css_scroll_y() const noexcept {
        return css_scroll_y_;
    }
    void set_css_scroll(bool x, bool y) noexcept {
        css_scroll_x_ = x;
        css_scroll_y_ = y;
    }

private:
    // Fifteen floats and four flags (64 of the slot's 64 bytes); see the header comment for why the
    // flags are not separate fields on the node.
    // `static_assert` in node.hpp pins the sizeof(ui::Node) consequence.
    float content_width_ = 0.0f;
    float content_height_ = 0.0f;
    float scroll_x_ = 0.0f;
    float scroll_y_ = 0.0f;
    float scrollport_left_ = 0.0f;
    float scrollport_top_ = 0.0f;
    float scrollport_right_ = 0.0f;
    float scrollport_bottom_ = 0.0f;
    float animation_target_x_ = 0.0f;
    float animation_target_y_ = 0.0f;
    float animation_budget_ = 0.0f;
    float lead_x_ = 0.0f;
    float lead_y_ = 0.0f;
    float bar_alpha_ = 0.0f;
    float bar_hold_ = 0.0f;
    bool bar_held_ = false;
    bool anchor_disabled_ = false;
    bool css_scroll_x_ = false;
    bool css_scroll_y_ = false;
};

} // namespace tessera::ui

// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tessera::ui::animation {

// Which content axis a scroll timeline reads (CSS scroll() orientation, issue #1721).
enum class ScrollAxis : std::uint8_t { X, Y };

// A scene-free scroll source for a scroll-driven animation (issue #1721, docs/design/
// animation-runtime.md section 18): pure stored floats plus a cached progress, so the caller (a
// later frame-pipeline slice feeding real scroller metrics) can update it outside any tick and
// the runtime can sample it without a scene walk. It never reads a clock; the same stored floats
// always produce bit-identical progress.
//
// `progress()` is `offset / max(0, content - viewport)` clamped to [0, 1] on the chosen axis:
// 0 at the start edge, 1 at the far edge. An extent that leaves nothing scrollable (content no
// larger than the viewport) yields 0 — there is nowhere to scrub. Non-finite inputs sanitize to
// 0 per field, mirroring the runtime's `sane_dt` discipline, so one bad metric cannot poison a
// frame. `epoch()` increments only when the computed progress actually changes, which is the
// wake signal a scrub-driven entry needs: a settled offset never bumps it.
class ScrollTimeline {
public:
    ScrollTimeline() = default;

    void set_axis(ScrollAxis axis) noexcept {
        if (axis_ != axis) {
            axis_ = axis;
            refresh();
        }
    }
    [[nodiscard]] ScrollAxis axis() const noexcept {
        return axis_;
    }

    // Stores one axis's scroll metrics (offset, viewport size, content size, all in the same
    // units) and refreshes the cached progress. The two-axis form below is a convenience over
    // calling this twice; both forms exist because a scroller reports both axes at once
    // (mirroring the scene's scroll reads) while a single-axis test or producer sets one.
    void set_axis_metrics(float offset, float viewport, float content) noexcept {
        if (axis_ == ScrollAxis::X) {
            offset_x_ = offset;
            viewport_x_ = viewport;
            content_x_ = content;
        } else {
            offset_y_ = offset;
            viewport_y_ = viewport;
            content_y_ = content;
        }
        refresh();
    }
    void set_metrics(float offset_x, float offset_y, float viewport_w, float viewport_h,
                     float content_w, float content_h) noexcept {
        offset_x_ = offset_x;
        offset_y_ = offset_y;
        viewport_x_ = viewport_w;
        viewport_y_ = viewport_h;
        content_x_ = content_w;
        content_y_ = content_h;
        refresh();
    }

    // The stored offset/viewport/content of one axis (raw, unsanitized; `progress()` is the
    // sanitized read). Diagnostics and the frame-pipeline producer use these.
    [[nodiscard]] float offset() const noexcept {
        return axis_ == ScrollAxis::X ? offset_x_ : offset_y_;
    }
    [[nodiscard]] float viewport() const noexcept {
        return axis_ == ScrollAxis::X ? viewport_x_ : viewport_y_;
    }
    [[nodiscard]] float content() const noexcept {
        return axis_ == ScrollAxis::X ? content_x_ : content_y_;
    }

    // The cached axis progress in [0, 1]; see the class comment for the exact rule.
    [[nodiscard]] double progress() const noexcept {
        return progress_;
    }
    // Monotonic count of progress changes since construction. A consumer compares the epoch it
    // last sampled against to learn whether the progress moved, without re-deriving it.
    [[nodiscard]] std::uint64_t epoch() const noexcept {
        return epoch_;
    }
    // True when the progress moved since the epoch observed at `last_epoch` was taken, i.e.
    // `epoch() != last_epoch`.
    [[nodiscard]] bool changed_since(std::uint64_t last_epoch) const noexcept {
        return epoch_ != last_epoch;
    }

    // The timeline of a per-axis pair reading `axis`'s metrics (see `ScrollTimelinePair`): a
    // `scroll(x)`/`scroll(y)` spec binds the member whose axis matches, so both axes scrub in
    // one frame through one borrowed pair. A null member yields null (clock-driven).
    [[nodiscard]] static const ScrollTimeline* for_axis(const ScrollTimeline* x_timeline,
                                                        const ScrollTimeline* y_timeline,
                                                        ScrollAxis axis) noexcept {
        return axis == ScrollAxis::X ? x_timeline : y_timeline;
    }

private:
    static float sanitize(float value) noexcept;
    double compute_progress() const noexcept;
    void refresh() noexcept;

    ScrollAxis axis_ = ScrollAxis::Y;
    float offset_x_ = 0.0F;
    float offset_y_ = 0.0F;
    float viewport_x_ = 0.0F;
    float viewport_y_ = 0.0F;
    float content_x_ = 0.0F;
    float content_y_ = 0.0F;
    double progress_ = 0.0;
    std::uint64_t epoch_ = 0;
};

// The borrowed per-axis timeline pair a `scroll()`-bound spec resolves through (issue #1721
// slice 2): `for_axis(timelines, axis)` is the pointer `AnimationInput::timeline` wants for that
// spec, so a scene mixing `scroll(x)` and `scroll(y)` scrubs both axes in one frame. The pair
// itself is borrowed (two pointers); the frame pipeline owns the two timelines it names.
struct ScrollTimelinePair {
    const ScrollTimeline* x = nullptr;
    const ScrollTimeline* y = nullptr;
};

[[nodiscard]] inline const ScrollTimeline* timeline_for_axis(const ScrollTimelinePair& pair,
                                                             ScrollAxis axis) noexcept {
    return ScrollTimeline::for_axis(pair.x, pair.y, axis);
}

} // namespace tessera::ui::animation

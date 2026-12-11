// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/timeline.hpp"

namespace tessera::ui::animation {

// What one TimelinePlayer tick did: still playing afterwards (keep waking the loop), or it
// reached its end on this tick and needs one final frame.
struct TimelineTickResult {
    bool keep_awake = false;
    bool finished = false;
};

// Owns a Timeline and the playback state around it: visibility and reduced motion. The player
// never reads a clock; the owner (usually the loop bridge) feeds it the same fixed-step `dt`
// as the animation runtime. Hiding a player holds its time instead of letting it jump by the
// hidden wall-clock span on the next frame, and showing it resumes from the held time unless
// the caller paused it meanwhile.
class TimelinePlayer {
public:
    TimelinePlayer() = default;
    explicit TimelinePlayer(Timeline timeline);

    // Starts or resumes. While hidden this only records intent to resume on show; the time
    // stays held until the player is visible again.
    void play() noexcept;
    // Pauses and cancels any pending resume-on-show.
    void pause() noexcept;
    void seek(double t) noexcept;

    // Hidden holds time (pausing a playing timeline); visible resumes a timeline this player
    // paused for hiding, unless pause() was called while hidden.
    void set_visible(bool visible) noexcept;
    // Delegates to the timeline: enabling seeks to the poster frame and pauses.
    void set_reduced_motion(bool enabled) noexcept;

    // Advances by `dt` seconds. A hidden player does not advance. `finished` is reported only
    // on the tick that reaches the end of a non-looping timeline.
    [[nodiscard]] TimelineTickResult tick(double dt) noexcept;

    [[nodiscard]] bool playing() const noexcept {
        return timeline_.playing();
    }
    [[nodiscard]] bool visible() const noexcept {
        return visible_;
    }
    [[nodiscard]] bool reduced_motion() const noexcept {
        return timeline_.reduced_motion();
    }
    [[nodiscard]] Timeline& timeline() noexcept {
        return timeline_;
    }
    [[nodiscard]] const Timeline& timeline() const noexcept {
        return timeline_;
    }

private:
    Timeline timeline_;
    bool visible_ = true;
    bool resume_on_visible_ = false;
};

} // namespace tessera::ui::animation

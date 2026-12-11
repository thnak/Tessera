// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/easing.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::animation {

// Identifies one track of a Timeline. 0 is never a track.
using TrackId = std::uint32_t;
inline constexpr TrackId kNoTrack = 0;

// Half-open scheduling window [begin, end] in seconds. A reversed window is normalized when it is
// added to a Timeline.
struct TimeRange {
    double begin = 0.0;
    double end = 0.0;

    [[nodiscard]] double length() const noexcept {
        return end > begin ? end - begin : 0.0;
    }
};

// Envelope helpers, the pure functions every animated figure otherwise rewrites:
//  - segment(t, a, b): 0 before a, 1 after b, linear between.
//  - smoothstep(q): the classic q*q*(3 - 2q) curve on a clamped input.
//  - fade(t, begin, end, fade_in, fade_out): a trapezoid over [begin, end] that ramps up over
//    `fade_in` seconds and down over `fade_out` seconds (0 outside the window).
[[nodiscard]] double segment(double t, double a, double b) noexcept;
[[nodiscard]] double smoothstep(double q) noexcept;
[[nodiscard]] double fade(double t, double begin, double end, double fade_in,
                          double fade_out) noexcept;

// One numeric channel over a time range: `from` before the range, an eased interpolation inside
// it, `to` after it. The value is a pure function of time, so a frame can be rendered in any
// order and a test can seek to it directly.
struct ScalarTrack {
    TimeRange range;
    double from = 0.0;
    double to = 0.0;
    Easing easing{};
};

// A deterministic, fixed-step timeline for figure animation: a set of scalar tracks plus playback
// state (time, rate, loop, poster). It never reads a clock; the owner feeds it `tick(dt)` from the
// fixed-step loop, exactly like the rest of the animation runtime. Seeking is explicit, so a
// golden test renders any frame without running the animation up to it.
class Timeline {
public:
    explicit Timeline(double duration = 0.0) noexcept;

    // Tracks are append-only; the returned id is stable for the life of the Timeline. Invalid
    // numbers are normalized (non-finite to 0, a reversed range is swapped).
    TrackId add_track(const ScalarTrack& track);

    // Adds one track per window, all with the same from/to/easing. The returned ids match
    // `windows` in order.
    std::vector<TrackId> stagger(std::span<const TimeRange> windows, double from, double to,
                                 const Easing& easing = {});

    void play() noexcept;
    void pause() noexcept;
    void seek(double t) noexcept;
    void set_loop(bool loop) noexcept;
    void set_rate(double rate) noexcept;
    void set_poster(double t) noexcept;
    // Reduced motion seeks to the poster frame and pauses; the figure draws a still.
    void set_reduced_motion(bool enabled) noexcept;

    // Advances by `dt` seconds scaled by the rate. Non-finite or negative `dt` changes nothing.
    // Returns true while the timeline is still playing.
    bool tick(double dt) noexcept;

    [[nodiscard]] double time() const noexcept {
        return time_;
    }
    [[nodiscard]] double duration() const noexcept {
        return duration_;
    }
    [[nodiscard]] double poster() const noexcept {
        return poster_;
    }
    [[nodiscard]] bool playing() const noexcept {
        return playing_;
    }
    [[nodiscard]] bool loop() const noexcept {
        return loop_;
    }
    [[nodiscard]] double rate() const noexcept {
        return rate_;
    }
    [[nodiscard]] bool reduced_motion() const noexcept {
        return reduced_motion_;
    }
    [[nodiscard]] std::size_t track_count() const noexcept {
        return tracks_.size();
    }
    [[nodiscard]] const ScalarTrack* track(TrackId id) const noexcept;
    // The track value at the current time; 0 for kNoTrack or an unknown id.
    [[nodiscard]] double sample(TrackId id) const noexcept;

private:
    std::vector<ScalarTrack> tracks_;
    double duration_ = 0.0;
    double time_ = 0.0;
    double poster_ = 0.0;
    double rate_ = 1.0;
    bool playing_ = false;
    bool loop_ = false;
    bool reduced_motion_ = false;
};

} // namespace tessera::ui::animation

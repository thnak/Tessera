// SPDX-License-Identifier: MIT
//
// The playback state of one Lottie (docs/specs/components/Lottie.md FR3-FR8): a position in
// composition frames that only `advance` moves. No clock and no decoder of its own, so it is
// exactly as deterministic as the steps it is given.

#pragma once

namespace tessera::ui::lottie {

class LottiePlayback {
public:
    static constexpr double kMinSpeed = 0.25;
    static constexpr double kMaxSpeed = 4.0;

    // The half-open frame range played. A change of range starts over.
    void set_range(double begin, double end, double frame_rate) noexcept;
    void set_loop(bool loop) noexcept;
    // A speed outside [kMinSpeed, kMaxSpeed] plays at 1.
    void set_speed(double speed) noexcept;
    // Playing again after the end starts over.
    void set_playing(bool playing) noexcept;
    // Reduced motion holds the first frame of the range and never advances.
    void set_reduced_motion(bool reduced) noexcept;

    // Moves on by `seconds`. True exactly once: when a play without `loop` reaches its end.
    [[nodiscard]] bool advance(double seconds) noexcept;

    // The composition frame to show.
    [[nodiscard]] double frame() const noexcept;
    // Time alone will change the frame.
    [[nodiscard]] bool running() const noexcept;
    [[nodiscard]] bool playing() const noexcept {
        return playing_;
    }
    [[nodiscard]] bool completed() const noexcept {
        return completed_;
    }
    [[nodiscard]] bool reduced_motion() const noexcept {
        return reduced_;
    }
    // Seconds until `frame()` next changes; meaningful while `running()`.
    [[nodiscard]] double seconds_to_next_frame() const noexcept;

private:
    double begin_ = 0.0;
    double length_ = 0.0;
    double rate_ = 0.0;
    double elapsed_ = 0.0; // frames since the start of the range
    double speed_ = 1.0;
    bool loop_ = false;
    bool playing_ = false;
    bool completed_ = false;
    bool reduced_ = false;
};

} // namespace tessera::ui::lottie

// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

// Shared frame scheduler for animated images and, later, the media engine (ADR-138 section 8.3).
// It owns only timeline arithmetic over the injected runtime::Clock: no allocations on `advance()`
// or deadline queries, deterministic under ManualClock, and no media session or A/V machinery.
// An image animation player and a media pipeline use the same frame-duration -> index/deadline
// rules, so looping/seek/late-advance behaviour cannot drift between them.
namespace tessera::runtime {

class Clock;

enum class FrameScheduleError : std::uint8_t {
    invalid_argument = 0,
    empty_timeline,    // no frames to schedule
    timeline_too_long, // more than FrameScheduler::kMaxFrames entries
};

enum class FramePlayState : std::uint8_t {
    stopped = 0,
    playing,
    paused,
    finished, // a finite loop count reached its end; the last frame is held
};

class FrameScheduler {
public:
    static constexpr std::size_t kMaxFrames = 4096;

    explicit FrameScheduler(const Clock& clock) noexcept;

    // Installs a timeline of per-frame durations in milliseconds. A zero duration is normalised
    // to 1 ms so a hostile file cannot create a zero-time loop; `loop_count == 0` loops forever,
    // a positive value is the number of complete plays. Resets playback to stopped at frame 0.
    [[nodiscard]] std::expected<void, FrameScheduleError>
    set_timeline(std::span<const std::uint32_t> durations_ms, std::uint32_t loop_count = 0);

    [[nodiscard]] std::expected<void, FrameScheduleError> play();
    void pause();
    void stop();

    [[nodiscard]] FramePlayState state() const noexcept;
    [[nodiscard]] std::uint32_t frame_count() const noexcept;
    [[nodiscard]] std::uint32_t frame_index() const noexcept;
    [[nodiscard]] std::uint64_t completed_loops() const noexcept;

    // Recomputes the current frame from `clock.now_seconds()`. Returns true when the displayed
    // frame index changed since the previous call (a finite finish that holds the last frame
    // returns false; check `state()` for the finished transition). A late advance (the clock jumped
    // over several frames) lands on the correct frame and loop without replaying intermediate ones.
    [[nodiscard]] bool advance();

    // Absolute clock deadline of the next frame change (or of the finite-loop finish), or nullopt
    // when stopped/paused/finished. The deadline is for the current (not yet advanced) clock time;
    // call `advance()` first when the clock moved.
    [[nodiscard]] std::optional<double> next_deadline_seconds() const noexcept;

private:
    [[nodiscard]] double elapsed_ms_at(double clock_seconds) const noexcept;
    [[nodiscard]] std::uint32_t index_for(double elapsed_ms) const noexcept;
    [[nodiscard]] std::uint64_t loops_for(double elapsed_ms) const noexcept;
    [[nodiscard]] std::uint64_t boundary_ms(double elapsed_ms, std::uint32_t index,
                                            std::uint64_t loops) const noexcept;

    const Clock& clock_;
    std::vector<std::uint64_t> ends_ms_;
    std::uint64_t total_ms_ = 0;
    std::uint32_t loop_count_ = 0;
    FramePlayState state_ = FramePlayState::stopped;
    double anchor_clock_seconds_ = 0.0;
    double anchor_elapsed_ms_ = 0.0;
    double current_elapsed_ms_ = 0.0;
    std::uint32_t index_ = 0;
    std::uint64_t completed_loops_ = 0;
};

} // namespace tessera::runtime

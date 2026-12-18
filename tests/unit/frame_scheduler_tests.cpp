// SPDX-License-Identifier: MIT
//
// Shared frame scheduler under ManualClock (issue #1791 slice 4): duration timeline, looping,
// finite loop completion, late advances, pause/resume/stop, zero-duration normalisation and bounds.

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/frame_scheduler.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace {

namespace runtime = tessera::runtime;

[[nodiscard]] bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_scheduler: " << message << "\n";
    }
    return condition;
}

[[nodiscard]] bool near_value(std::optional<double> value, double expected) {
    return value.has_value() && (*value - expected) < 1.0e-6 && (expected - *value) < 1.0e-6;
}

bool looping_timeline() {
    runtime::ManualClock clock;
    runtime::FrameScheduler scheduler(clock);
    bool ok = expect(scheduler.next_deadline_seconds() == std::nullopt && !scheduler.advance(),
                     "an unconfigured scheduler is idle") &&
              true;
    ok = expect(scheduler.play().error() == runtime::FrameScheduleError::empty_timeline,
                "playing without a timeline is empty_timeline") &&
         ok;
    const std::array<std::uint32_t, 2> durations = {100U, 150U};
    ok = expect(scheduler.set_timeline(durations, 0U).has_value(), "timeline is accepted") && ok;
    ok = expect(scheduler.frame_count() == 2U && scheduler.frame_index() == 0U &&
                    scheduler.state() == runtime::FramePlayState::stopped,
                "set_timeline resets to stopped at frame 0") &&
         ok;
    ok = expect(scheduler.play().has_value() &&
                    scheduler.state() == runtime::FramePlayState::playing,
                "play starts the scheduler") &&
         ok;
    ok = expect(near_value(scheduler.next_deadline_seconds(), 0.1),
                "first deadline is at 100 ms") &&
         ok;
    ok = expect(!scheduler.advance() && scheduler.frame_index() == 0U,
                "advance at t=0 stays on frame 0") &&
         ok;
    clock.advance(0.05);
    ok = expect(!scheduler.advance() && scheduler.frame_index() == 0U,
                "mid-frame advance keeps the frame") &&
         ok;
    clock.advance(0.05);
    ok = expect(scheduler.advance() && scheduler.frame_index() == 1U,
                "advance at the 100 ms boundary moves to frame 1") &&
         ok;
    ok = expect(near_value(scheduler.next_deadline_seconds(), 0.25),
                "next deadline is frame 1's 250 ms end") &&
         ok;
    clock.advance(0.10);
    ok = expect(!scheduler.advance() && scheduler.frame_index() == 1U,
                "inside frame 1 stays on frame 1") &&
         ok;
    clock.advance(0.05);
    ok = expect(scheduler.advance() && scheduler.frame_index() == 0U &&
                    scheduler.completed_loops() == 1U,
                "the end of the timeline loops to frame 0") &&
         ok;
    ok = expect(near_value(scheduler.next_deadline_seconds(), 0.35),
                "looped deadline advances by the loop period") &&
         ok;
    clock.advance(0.50); // t=0.75: three loops + 0 ms -> frame 0
    ok = expect(!scheduler.advance() && scheduler.frame_index() == 0U &&
                    scheduler.completed_loops() == 3U,
                "a late advance lands on the correct loop and frame") &&
         ok;
    clock.advance(0.10); // t=0.85: local 100 ms -> frame 1
    ok = expect(scheduler.advance() && scheduler.frame_index() == 1U &&
                    scheduler.completed_loops() == 3U,
                "a late advance into a frame boundary picks the next frame") &&
         ok;
    return ok;
}

bool finite_loops_and_restart() {
    runtime::ManualClock clock;
    runtime::FrameScheduler scheduler(clock);
    const std::array<std::uint32_t, 2> durations = {100U, 100U};
    bool ok = expect(scheduler.set_timeline(durations, 2U).has_value(), "two-loop timeline") && true;
    ok = expect(scheduler.play().has_value(), "play finite timeline") && ok;
    ok = expect(scheduler.advance() == false && scheduler.frame_index() == 0U, "starts on frame 0") &&
         ok;
    clock.advance(0.15);
    ok = expect(scheduler.advance() && scheduler.frame_index() == 1U &&
                    scheduler.completed_loops() == 0U,
                "finite loop enters frame 1 in the first loop") &&
         ok;
    ok = expect(near_value(scheduler.next_deadline_seconds(), 0.2),
                "deadline is the loop boundary") &&
         ok;
    clock.advance(0.25); // t=0.40 = end of second loop
    ok = expect(!scheduler.advance() && scheduler.frame_index() == 1U &&
                    scheduler.state() == runtime::FramePlayState::finished &&
                    scheduler.completed_loops() == 2U,
                "a finite loop count finishes holding the last frame") &&
         ok;
    ok = expect(scheduler.next_deadline_seconds() == std::nullopt,
                "finished playback has no deadline") &&
         ok;
    ok = expect(!scheduler.advance() && scheduler.frame_index() == 1U,
                "advancing after finish changes nothing") &&
         ok;
    ok = expect(scheduler.play().has_value() &&
                    scheduler.frame_index() == 0U &&
                    scheduler.completed_loops() == 0U &&
                    scheduler.state() == runtime::FramePlayState::playing,
                "play restarts a finished timeline from frame 0") &&
         ok;
    ok = expect(near_value(scheduler.next_deadline_seconds(), 0.5),
                "restarted deadline is anchored at the restart instant") &&
         ok;
    return ok;
}

bool pause_resume_stop() {
    runtime::ManualClock clock;
    runtime::FrameScheduler scheduler(clock);
    const std::array<std::uint32_t, 2> durations = {100U, 100U};
    bool ok = expect(scheduler.set_timeline(durations, 0U).has_value() &&
                        scheduler.play().has_value(),
                    "looping timeline plays") &&
              true;
    clock.advance(0.05);
    ok = expect(!scheduler.advance() && scheduler.frame_index() == 0U, "advance mid-frame") && ok;
    scheduler.pause();
    ok = expect(scheduler.state() == runtime::FramePlayState::paused &&
                    scheduler.next_deadline_seconds() == std::nullopt,
                "pause freezes the clock and clears the deadline") &&
         ok;
    clock.advance(0.50);
    ok = expect(!scheduler.advance() && scheduler.frame_index() == 0U,
                "clock movement while paused does not advance frames") &&
         ok;
    ok = expect(scheduler.play().has_value() &&
                    scheduler.state() == runtime::FramePlayState::playing,
                "resume continues playback") &&
         ok;
    ok = expect(near_value(scheduler.next_deadline_seconds(), 0.6),
                "resume keeps the paused position (deadline 0.6)") &&
         ok;
    clock.advance(0.05); // t=0.60
    ok = expect(scheduler.advance() && scheduler.frame_index() == 1U,
                "resume reaches frame 1 at the original remaining delay") &&
         ok;
    scheduler.stop();
    ok = expect(scheduler.state() == runtime::FramePlayState::stopped &&
                    scheduler.frame_index() == 0U && scheduler.completed_loops() == 0U &&
                    scheduler.next_deadline_seconds() == std::nullopt,
                "stop resets to frame 0 and clears deadline") &&
         ok;
    return ok;
}

bool validation_and_normalisation() {
    runtime::ManualClock clock;
    runtime::FrameScheduler scheduler(clock);
    bool ok = expect(scheduler.set_timeline({}).error() ==
                         runtime::FrameScheduleError::empty_timeline,
                    "an empty timeline is rejected") &&
              true;
    std::vector<std::uint32_t> too_many(runtime::FrameScheduler::kMaxFrames + 1U, 1U);
    ok = expect(scheduler.set_timeline(too_many).error() ==
                    runtime::FrameScheduleError::timeline_too_long,
                "more than kMaxFrames is rejected") &&
         ok;
    const std::array<std::uint32_t, 2> zeroed = {0U, 0U};
    ok = expect(scheduler.set_timeline(zeroed, 0U).has_value(),
                "zero durations are accepted and normalised") &&
         ok;
    ok = expect(scheduler.play().has_value() && !scheduler.advance(), "zero timeline plays") && ok;
    ok = expect(near_value(scheduler.next_deadline_seconds(), 0.001),
                "zero duration becomes 1 ms (no zero-time loop)") &&
         ok;
    clock.advance(0.001);
    ok = expect(scheduler.advance() && scheduler.frame_index() == 1U,
                "normalised frames advance at 1 ms") &&
         ok;
    clock.advance(0.001);
    ok = expect(scheduler.advance() && scheduler.frame_index() == 0U &&
                    scheduler.completed_loops() == 1U,
                "normalised frames loop after two 1 ms frames") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = looping_timeline() && ok;
    ok = finite_loops_and_restart() && ok;
    ok = pause_resume_stop() && ok;
    ok = validation_and_normalisation() && ok;
    if (!ok) {
        tessera::testing::err() << "frame_scheduler: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "frame_scheduler: ok\n";
    return 0;
}

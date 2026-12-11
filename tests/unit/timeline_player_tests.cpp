// SPDX-License-Identifier: MIT

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/loop_bridge.hpp"
#include "tessera/ui/animation/timeline_player.hpp"

#include <cmath>

namespace {

using tessera::runtime::FixedStepConfig;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::runtime::RuntimeLoopConfig;
using tessera::ui::animation::tick_timeline;
using tessera::ui::animation::Timeline;
using tessera::ui::animation::TimelinePlayer;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "timeline-player: " << message << "\n";
        ++failures;
    }
    return condition;
}

bool near(double lhs, double rhs, double tolerance = 1e-9) {
    return std::abs(lhs - rhs) <= tolerance;
}

Timeline player_timeline() {
    Timeline timeline(1.0);
    timeline.set_poster(0.4);
    return timeline;
}

RuntimeLoop loop_for(ManualClock& clock) {
    return RuntimeLoop(clock, RuntimeLoopConfig{FixedStepConfig{60.0, 250.0, 5, 1.0}, true});
}

void playback_and_wake() {
    ManualClock clock;
    RuntimeLoop loop = loop_for(clock);
    TimelinePlayer player(player_timeline());

    auto result = tick_timeline(player, loop, 0.25);
    expect(!result.keep_awake && !result.finished, "a fresh player is paused");
    expect(!loop.should_render(), "a paused player requests no frame");

    player.play();
    result = tick_timeline(player, loop, 0.25);
    expect(result.keep_awake && !result.finished, "a playing player keeps awake");
    expect(loop.should_render(), "a playing player requests a frame");
    (void)loop.tick();

    result = tick_timeline(player, loop, 0.5);
    expect(result.keep_awake && !result.finished, "the player is still playing mid-run");
    expect(loop.should_render(), "the player rearms the frame");
    (void)loop.tick();

    result = tick_timeline(player, loop, 0.5);
    expect(!result.keep_awake && result.finished, "the finishing tick reports finished");
    expect(near(player.timeline().time(), 1.0), "time clamps at the duration");
    expect(loop.should_render(), "the finishing tick requests one final frame");
    (void)loop.tick();

    result = tick_timeline(player, loop, 0.5);
    expect(!result.keep_awake && !result.finished, "a finished player does not repeat finished");
    expect(!loop.should_render(), "a finished player requests nothing");
}

void hidden_player_holds_time() {
    ManualClock clock;
    RuntimeLoop loop = loop_for(clock);
    TimelinePlayer player(player_timeline());
    player.play();
    (void)tick_timeline(player, loop, 0.25);
    (void)loop.tick();

    player.set_visible(false);
    expect(!player.visible() && !player.playing(), "hiding pauses the timeline");
    auto result = tick_timeline(player, loop, 0.5);
    expect(!result.keep_awake && !result.finished, "a hidden player does not tick");
    expect(near(player.timeline().time(), 0.25), "hidden time is held, not accumulated");
    expect(!loop.should_render(), "a hidden player requests no frame");

    player.set_visible(true);
    expect(player.playing(), "showing resumes a timeline hidden while playing");
    result = tick_timeline(player, loop, 0.25);
    expect(result.keep_awake, "a resumed player keeps awake");
    expect(near(player.timeline().time(), 0.5), "resume continues from the held time");
}

void hidden_pause_cancels_resume() {
    ManualClock clock;
    RuntimeLoop loop = loop_for(clock);
    TimelinePlayer player(player_timeline());
    player.play();
    player.set_visible(false);
    player.pause();
    player.set_visible(true);
    expect(!player.playing(), "pause while hidden cancels resume-on-show");
    const auto result = tick_timeline(player, loop, 0.25);
    expect(!result.keep_awake && !loop.should_render(), "the cancelled player stays asleep");
}

void hidden_play_defers_until_visible() {
    TimelinePlayer player(player_timeline());
    player.set_visible(false);
    player.play();
    expect(!player.playing(), "play while hidden does not advance the timeline");
    player.set_visible(true);
    expect(player.playing(), "the deferred play starts on show");
}

void reduced_motion_holds_poster() {
    ManualClock clock;
    RuntimeLoop loop = loop_for(clock);
    TimelinePlayer player(player_timeline());
    player.play();
    (void)tick_timeline(player, loop, 0.75);
    (void)loop.tick();

    player.set_reduced_motion(true);
    expect(player.reduced_motion(), "reduced motion is reported");
    expect(!player.playing(), "reduced motion pauses");
    expect(near(player.timeline().time(), 0.4), "reduced motion seeks the poster frame");

    const auto result = tick_timeline(player, loop, 0.25);
    expect(!result.keep_awake && !result.finished, "the poster frame does not keep awake");
    expect(!loop.should_render(), "the poster frame requests no frame");
}

void looping_never_finishes() {
    TimelinePlayer player(player_timeline());
    player.timeline().set_loop(true);
    player.play();
    const auto result = player.tick(1.25);
    expect(result.keep_awake && !result.finished, "a looping player never reports finished");
    expect(near(player.timeline().time(), 0.25), "a looping player wraps its time");
}

} // namespace

int main() {
    playback_and_wake();
    hidden_player_holds_time();
    hidden_pause_cancels_resume();
    hidden_play_defers_until_visible();
    reduced_motion_holds_poster();
    looping_never_finishes();
    return failures == 0 ? 0 : 1;
}

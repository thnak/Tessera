// SPDX-License-Identifier: MIT
//
// Live-window controls, events/rate limits, stall vs buffering and source fallback
// (docs/specs/media-components-v1.md; issue #1793), driven by FakeMediaProvider + ManualClock.

#include "media_components_test_support.hpp"

#include <cmath>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace {
using namespace media_components_test;

void live_window_controls() {
    Fixture fixture(MediaElementKind::Video, {.id = "live-player"},
                    hls("https://x.test/live.m3u8", true));
    (void)fixture.player->set_preload(PreloadMode::Auto);
    expect(fixture.player->mount().has_value(), "live mounts");
    expect(fixture.player->state().is_live && std::isinf(fixture.player->state().duration),
           "a live source has an infinite duration");
    expect(fixture.player->state().seekable_start == 940.0 &&
               fixture.player->state().seekable_end == 1000.0,
           "the live window spans [edge - window, edge]");
    expect(fixture.player->state().position == 996.0 &&
               fixture.player->state().live_latency.has_value() &&
               *fixture.player->state().live_latency == 4.0,
           "live playback starts behind the live edge with its latency");
    expect(fixture.player->live_button_visible() && fixture.player->live_latency_visible() &&
               !fixture.player->live_button_pressed(),
           "live parts show and the live button reads unpressed behind the edge");
    expect(fixture.player->seek_bar_start() == 940.0 && fixture.player->seek_bar_end() == 1000.0,
           "the seek bar spans the live window");
    expect(fixture.player->play().has_value(), "live play starts");
    fixture.advance(2.0);
    expect(fixture.player->state().seekable_start == 942.0 &&
               fixture.player->state().seekable_end == 1002.0,
           "the live window advances with the live edge");

    expect(fixture.player->seek(945.0).has_value(), "seek inside the live window succeeds");
    expect(has_kind(fixture.events, MediaEventKind::Seeking) &&
               last_of(fixture.events, MediaEventKind::Seeked) != nullptr &&
               last_of(fixture.events, MediaEventKind::Seeked)->position == 945.0,
           "live seek fires onSeeking and onSeeked");
    expect(fixture.player->seek_to_live().has_value(), "live button returns to the live edge");
    const MediaEvent* seeked = last_of(fixture.events, MediaEventKind::Seeked);
    expect(seeked != nullptr && seeked->position == 1002.0 &&
               fixture.player->live_button_pressed() &&
               fixture.player->state().live_latency.has_value() &&
               *fixture.player->state().live_latency == 0.0,
           "returning to live seeks to the edge and presses the live button");
    expect(fixture.player->seek(500.0).has_value(), "seek below the window clamps");
    expect(fixture.player->state().position == 942.0,
           "a live seek clamps to the oldest available point");
    expect(fixture.player->seek(5000.0).has_value(), "seek past the edge clamps");
    expect(fixture.player->state().position == 1002.0, "a live seek clamps to the live edge");

    // Pausing keeps the position inside the window until the window moves past it; playback then
    // resumes at the oldest available point with one onSeeked.
    expect(fixture.player->seek(942.0).has_value(), "seek to window start");
    expect(fixture.player->pause().has_value(), "live pause");
    const std::size_t seeked_before = count_kind(fixture.events, MediaEventKind::Seeked);
    fixture.advance(10.0);
    expect(fixture.player->state().playing,
           "window moving past a paused position resumes playback");
    expect(fixture.player->state().position == 952.0, "resume lands at the oldest available point");
    expect(count_kind(fixture.events, MediaEventKind::Seeked) == seeked_before + 1,
           "window slip fires exactly one onSeeked");
    fixture.player->set_loop(true);
    const std::size_t ended_before = count_kind(fixture.events, MediaEventKind::Ended);
    fixture.advance(500.0);
    expect(count_kind(fixture.events, MediaEventKind::Ended) == ended_before,
           "loop and onEnded do not apply to a live source");
    expect(fixture.player->state().playing && !fixture.player->state().ended,
           "a live source keeps playing past any duration");
}

void idle_live_does_not_self_start() {
    Fixture fixture(MediaElementKind::Video, {.id = "idle-live"},
                    hls("https://x.test/idle.m3u8", true));
    (void)fixture.player->set_preload(PreloadMode::Auto);
    expect(fixture.player->mount().has_value(), "idle live mounts");
    fixture.advance(200.0);
    expect(!fixture.player->state().playing && !fixture.player->state().ended,
           "a mounted live player that never played does not resume on its own");
    expect(fixture.player->play().has_value(), "idle live starts on play");
    expect(fixture.player->state().position >= fixture.player->state().seekable_start &&
               fixture.player->state().position <= fixture.player->state().seekable_end &&
               fixture.player->state().live_latency.has_value(),
           "playing a stale live position lands inside the live window");
}

void events_and_chrome() {
    Fixture fixture(MediaElementKind::Video, {.id = "events-player"}, progressive());
    (void)fixture.player->set_sources(MediaPlayer::single_source("clips/hero.mp4", "video/mp4"));
    expect(fixture.player->mount().has_value(), "events source mounts");
    expect(count_kind(fixture.events, MediaEventKind::Ready) == 1, "one onReady");
    expect(fixture.player->play().has_value(), "play");
    expect(last_of(fixture.events, MediaEventKind::PlayingChange) != nullptr &&
               last_of(fixture.events, MediaEventKind::PlayingChange)->playing,
           "play fires onPlayingChange(true)");
    expect(fixture.player->pause().has_value(), "pause");
    expect(!last_of(fixture.events, MediaEventKind::PlayingChange)->playing,
           "pause fires onPlayingChange(false)");
    expect(fixture.player->play().has_value(), "play again");

    // Time updates and progress are rate-limited to at most 4 per second.
    const std::size_t progress_before = count_kind(fixture.events, MediaEventKind::Progress);
    const std::size_t time_before = count_kind(fixture.events, MediaEventKind::TimeUpdate);
    for (int i = 0; i < 40; ++i) {
        fixture.advance(0.025); // 1 second of 40 ticks
    }
    expect(count_kind(fixture.events, MediaEventKind::Progress) - progress_before <= 4,
           "onProgress is rate-limited to at most 4/s");
    expect(count_kind(fixture.events, MediaEventKind::TimeUpdate) - time_before <= 4,
           "onTimeUpdate is rate-limited to at most 4/s");
    expect(count_kind(fixture.events, MediaEventKind::TimeUpdate) - time_before >= 1,
           "playing emits time updates");
    expect(count_kind(fixture.events, MediaEventKind::Progress) - progress_before >= 1,
           "progress emits onProgress while data flows");
    expect(fixture.player->pause().has_value(), "pause for no-time-update check");
    const std::size_t time_paused = count_kind(fixture.events, MediaEventKind::TimeUpdate);
    for (int i = 0; i < 20; ++i) {
        fixture.advance(0.1);
    }
    expect(count_kind(fixture.events, MediaEventKind::TimeUpdate) == time_paused,
           "onTimeUpdate does not fire while paused");
    expect(fixture.player->play().has_value(), "resume");

    // Rate: allowed 0.5..2, onRateChange, and the rate menu values.
    const std::span<const double> rates = MediaPlayer::rate_menu_values();
    expect(rates.size() == 6 && rates[0] == 0.5 && rates[1] == 0.75 && rates[2] == 1.0 &&
               rates[3] == 1.25 && rates[4] == 1.5 && rates[5] == 2.0,
           "the rate menu lists 0.5, 0.75, 1, 1.25, 1.5 and 2");
    expect(fixture.player->set_rate(1.5), "rate 1.5 accepted");
    expect(last_of(fixture.events, MediaEventKind::RateChange)->rate == 1.5,
           "onRateChange fires with the new rate");
    expect(!fixture.player->set_rate(3.0), "rate above 2 is refused");
    expect(!fixture.player->set_rate(0.25), "rate below 0.5 is refused");
    expect(fixture.player->state().rate == 1.5, "a refused rate keeps the previous value");
    expect(fixture.player->set_rate(0.5), "rate 0.5 accepted");
    expect(last_of(fixture.events, MediaEventKind::RateChange)->rate == 0.5,
           "onRateChange fires for 0.5");
    expect(fixture.player->set_rate(1.0), "restore rate 1");

    // Seeking from the ref/prop fires onSeeking then onSeeked.
    const std::size_t seeking_before = count_kind(fixture.events, MediaEventKind::Seeking);
    expect(fixture.player->seek(4.0).has_value(), "seek 4s");
    expect(count_kind(fixture.events, MediaEventKind::Seeking) == seeking_before + 1 &&
               last_of(fixture.events, MediaEventKind::Seeking)->position == 4.0 &&
               last_of(fixture.events, MediaEventKind::Seeked)->position == 4.0 &&
               fixture.player->state().position == 4.0,
           "onSeeking and onSeeked carry the target position");

    // Volume and mute changes.
    fixture.player->set_volume(0.5);
    expect(last_of(fixture.events, MediaEventKind::VolumeChange)->volume == 0.5 &&
               !last_of(fixture.events, MediaEventKind::VolumeChange)->muted,
           "onVolumeChange carries volume and muted");
    fixture.player->set_muted(true);
    expect(last_of(fixture.events, MediaEventKind::VolumeChange)->muted,
           "muting fires onVolumeChange");

    // End and loop.
    Fixture end_fixture(MediaElementKind::Video, {.id = "end-player"},
                        progressive("short.mp4", 1.0));
    (void)end_fixture.player->set_sources(MediaPlayer::single_source("short.mp4", "video/mp4"));
    expect(end_fixture.player->mount().has_value() && end_fixture.player->play().has_value(),
           "short source plays");
    end_fixture.advance(0.5);
    expect(end_fixture.player->state().playing && !end_fixture.player->state().ended,
           "still playing halfway");
    end_fixture.advance(0.6);
    expect(end_fixture.player->state().ended && !end_fixture.player->state().playing &&
               count_kind(end_fixture.events, MediaEventKind::Ended) == 1,
           "reaching the end fires onEnded once");
    Fixture loop_fixture(MediaElementKind::Video, {.id = "loop-player"},
                         progressive("loop.mp4", 1.0));
    (void)loop_fixture.player->set_sources(MediaPlayer::single_source("loop.mp4", "video/mp4"));
    loop_fixture.player->set_loop(true);
    expect(loop_fixture.player->mount().has_value() && loop_fixture.player->play().has_value(),
           "loop source plays");
    loop_fixture.advance(1.2);
    expect(count_kind(loop_fixture.events, MediaEventKind::Ended) == 0 &&
               loop_fixture.player->state().playing && !loop_fixture.player->state().ended,
           "loop does not fire onEnded and keeps playing");

    // onBuffering can be true while data flows; onStalled is the no-progress threshold.
    FakeSourceSpec buffering = progressive("buffer.mp4", 10.0);
    buffering.buffered_start = 0.0;
    buffering.buffered_rate = 2.0;
    buffering.buffering_until_seconds = 0.4;
    Fixture buffering_fixture(MediaElementKind::Video, {.id = "buffering-player"}, buffering);
    (void)buffering_fixture.player->set_sources(
        MediaPlayer::single_source("buffer.mp4", "video/mp4"));
    expect(buffering_fixture.player->mount().has_value() &&
               buffering_fixture.player->play().has_value(),
           "buffering source plays");
    buffering_fixture.advance(0.2);
    expect(last_of(buffering_fixture.events, MediaEventKind::Buffering) != nullptr &&
               last_of(buffering_fixture.events, MediaEventKind::Buffering)->buffering &&
               !has_kind(buffering_fixture.events, MediaEventKind::Stalled),
           "buffering true while data still flows is not a stall");
    buffering_fixture.advance(0.4);
    expect(!last_of(buffering_fixture.events, MediaEventKind::Buffering)->buffering,
           "buffering clears once data arrives");

    FakeSourceSpec stalled = progressive("stall.mp4", 10.0);
    stalled.buffered_start = 0.0;
    stalled.buffered_rate = 2.0;
    stalled.stall_after_seconds = 0.0;
    stalled.stall_duration_seconds = 10.0;
    Fixture stalled_fixture(MediaElementKind::Video, {.id = "stalled-player"}, stalled);
    (void)stalled_fixture.player->set_sources(MediaPlayer::single_source("stall.mp4", "video/mp4"));
    expect(stalled_fixture.player->mount().has_value() &&
               stalled_fixture.player->play().has_value(),
           "stalled source plays");
    for (int i = 0; i < 3; ++i) {
        stalled_fixture.advance(0.25); // 0.75s: below the 1.0s stall threshold
    }
    expect(!has_kind(stalled_fixture.events, MediaEventKind::Stalled) ||
               !last_of(stalled_fixture.events, MediaEventKind::Stalled)->stalled,
           "no stalled report before the threshold");
    stalled_fixture.advance(0.5); // 1.25s
    expect(last_of(stalled_fixture.events, MediaEventKind::Stalled) != nullptr &&
               last_of(stalled_fixture.events, MediaEventKind::Stalled)->stalled,
           "onStalled fires once network makes no progress past the threshold");
    expect(has_kind(stalled_fixture.events, MediaEventKind::Buffering),
           "onBuffering is a separate event from onStalled");
}

void source_selection_fallback() {
    FakeMediaProvider provider;
    MediaResourceGovernor governor;
    rt::ManualClock clock;
    FakeSourceSpec unsupported = progressive("no.mp4");
    unsupported.can_decode = DecodeSupport::No;
    FakeSourceSpec failing = progressive("fail.mp4");
    failing.open_error = MediaError{MediaErrorCode::Network, "offline"};
    FakeSourceSpec playable = progressive("ok.mp4");
    provider.add_source(unsupported);
    provider.add_source(failing);
    provider.add_source(playable);
    std::vector<MediaEvent> events;
    MediaPlayer player(MediaElementKind::Video, provider, clock, governor, {.id = "select-player"});
    player.set_event_handler([&](const MediaEvent& event) { events.push_back(event); });
    expect(player
               .set_sources(
                   {{"no.mp4", "video/mp4"}, {"fail.mp4", "video/mp4"}, {"ok.mp4", "video/mp4"}})
               .has_value(),
           "source list accepted");
    expect(player.mount().has_value(), "fallback selects the playable source");
    expect(provider.open_count() == 2, "the can_decode==no source is skipped without an open");
    expect(count_kind(events, MediaEventKind::Ready) == 1 &&
               count_kind(events, MediaEventKind::Error) == 0,
           "fallback reaches Ready without onError");

    MediaPlayer failing_player(MediaElementKind::Video, provider, clock, governor,
                               {.id = "fail-player"});
    std::vector<MediaEvent> fail_events;
    failing_player.set_event_handler(
        [&](const MediaEvent& event) { fail_events.push_back(event); });
    expect(failing_player.set_sources({{"fail.mp4", "video/mp4"}}).has_value(), "fail source set");
    expect(!failing_player.mount().has_value(), "all sources failing returns an error");
    expect(count_kind(fail_events, MediaEventKind::Error) == 1 &&
               last_of(fail_events, MediaEventKind::Error)->error.code == MediaErrorCode::Network,
           "onError fires once after all sources fail");
}

} // namespace

int main() {
    live_window_controls();
    idle_live_does_not_self_start();
    events_and_chrome();
    source_selection_fallback();
    return finish();
}

// SPDX-License-Identifier: MIT
//
// Audio-master A/V sync (issue #1303) with the fake decoder, the manual audio device and the manual
// clock: which picture is current at which device position, what a seek, a loop, a mute, a lost
// device and an underrun do, and that a paused player asks for no tick.

#include "media_components_test_support.hpp"
#include "tessera/hal/manual_audio_output.hpp"

#include <cmath>

using namespace media_components_test;
namespace hal = tessera::hal;

namespace {

FakeSourceSpec movie(double frame_rate = 25.0, double duration = 4.0) {
    FakeSourceSpec spec = progressive("movie.mp4", duration);
    spec.frame_rate = frame_rate;
    spec.audio = hal::AudioFormat{48000, 2};
    return spec;
}

struct SyncFixture {
    hal::ManualAudioOutput audio;
    Fixture base;

    explicit SyncFixture(FakeSourceSpec spec, bool sound = true,
                         MediaElementKind kind = MediaElementKind::Video)
        : base(kind, config(sound ? &audio : nullptr), std::move(spec)) {
        expect(base.player->mount().has_value(), "mount");
    }
    static MediaPlayerConfig config(hal::AudioOutput* output) {
        MediaPlayerConfig out;
        out.id = "sync";
        out.audio_output = output;
        return out;
    }
    MediaPlayer& player() {
        return *base.player;
    }
    void play() {
        expect(player().play().has_value(), "play");
        base.provider.pump(base.clock.now_seconds());
        player().tick();
    }
    // `device` seconds of sound pass while the wall clock moves `wall`.
    void step(double wall, double device) {
        base.provider.pump(base.clock.now_seconds());
        audio.advance(device);
        base.advance(wall);
    }
    double picture() {
        return player().current_frame() != nullptr ? player().current_frame()->pts : -1.0;
    }
};

bool near(double a, double b, double tolerance = 1e-6) {
    return std::fabs(a - b) <= tolerance;
}

void audio_is_the_master() {
    SyncFixture f(movie());
    f.play();
    expect(f.audio.streams().size() == 1 && f.audio.streams()[0]->running, "play opens the device");
    // The device runs 10% slow against the wall clock: the position and the picture follow it.
    for (int i = 0; i < 20; ++i) {
        f.step(0.05, 0.045);
        const double heard = 0.045 * (i + 1);
        expect(near(f.player().state().position, heard, 1e-4), "the position is the device's");
        expect(f.picture() <= heard + 1e-6 && f.picture() > heard - 0.04 - 1e-3,
               "the picture is the newest one that is due");
    }
    const VideoSchedulerStats& stats = f.player().video_stats();
    expect(stats.presented > 10 && stats.dropped_late > 0,
           "pictures the device overtook are dropped, not shown late");
    expect(f.base.provider.counters().slots_reused > 10, "slots go back to the decoder");
}

void early_frames_are_held() {
    SyncFixture f(movie(10.0));
    f.play();
    expect(near(f.picture(), 0.0), "the first picture shows at once");
    const std::uint64_t serial = f.player().frame_serial();
    f.step(0.05, 0.05);
    expect(f.player().frame_serial() == serial, "an early picture waits for its time");
    expect(near(f.player().next_wake() - f.base.clock.now_seconds(), 0.05, 1e-4),
           "the next tick is the next picture's time");
    f.step(0.05, 0.05);
    expect(near(f.picture(), 0.1), "the picture changes when it is due");
}

void starvation_and_buffering() {
    SyncFixture f(movie());
    f.play();
    f.step(0.1, 0.1);
    // The decoder stops: the device plays what it has and the clock stands still.
    for (int i = 0; i < 10; ++i) {
        f.audio.advance(0.05);
        f.base.advance(0.05);
    }
    const double held = f.player().state().position;
    expect(held <= 0.3 + 1e-3 && f.player().state().buffering, "an underrun holds the clock");
    f.audio.advance(0.05);
    f.base.advance(0.05);
    expect(near(f.player().state().position, held), "the clock does not run without sound");
    f.step(0.0, 0.0);
    f.step(0.05, 0.05);
    expect(f.player().state().position > held && !f.player().state().buffering,
           "playback goes on when sound arrives");
}

void seek_starts_an_epoch() {
    SyncFixture f(movie());
    f.play();
    f.step(0.2, 0.2);
    const double before = f.picture();
    expect(f.player().seek(2.0).has_value(), "seek");
    expect(near(f.picture(), before), "the old picture stays until the new one arrives");
    expect(f.audio.streams()[0]->flushes >= 1 && f.audio.streams()[0]->written_frames == 0,
           "queued sound is dropped");
    f.step(0.0, 0.0);
    expect(near(f.picture(), 2.0), "the first picture after the seek is the target");
    f.step(0.1, 0.1);
    expect(near(f.player().state().position, 2.1, 1e-4), "the device clock continues from there");

    // A paused player shows the picture it was seeked to and then rests.
    expect(f.player().pause().has_value() && f.player().seek(1.0).has_value(), "seek while paused");
    f.step(0.1, 0.1);
    expect(near(f.picture(), 1.0) && near(f.player().state().position, 1.0),
           "a paused seek shows its picture without moving the clock");
}

void paused_player_is_idle() {
    SyncFixture f(movie());
    f.play();
    f.step(0.1, 0.1);
    expect(f.player().pause().has_value(), "pause");
    f.base.provider.pump(f.base.clock.now_seconds());
    const std::uint64_t serial = f.player().frame_serial();
    const std::size_t pushed = f.base.provider.counters().frames_pushed;
    const double position = f.player().state().position;
    expect(f.player().next_wake() == kInfiniteDuration && !f.audio.streams()[0]->running,
           "a paused player needs no tick and lets the device sleep");
    for (int i = 0; i < 100; ++i) {
        f.step(0.05, 0.05);
    }
    expect(f.player().frame_serial() == serial && f.player().state().position == position,
           "nothing changes while paused");
    expect(f.base.provider.counters().frames_pushed == pushed, "a full queue stops the decoder");
    f.play();
    f.step(0.1, 0.1);
    expect(near(f.player().state().position, position + 0.1, 1e-4), "play resumes in place");
}

void hidden_video_stops() {
    SyncFixture f(movie());
    f.play();
    f.step(0.1, 0.1);
    f.player().set_hidden(true);
    expect(f.player().state().playing && f.player().next_wake() == kInfiniteDuration &&
               !f.audio.streams()[0]->running,
           "a hidden video stops its clock without being paused");
    const double position = f.player().state().position;
    f.step(5.0, 5.0);
    expect(near(f.player().state().position, position), "a hidden video does not advance");
    f.player().set_hidden(false);
    f.step(0.1, 0.1);
    expect(near(f.player().state().position, position + 0.1, 1e-4), "it goes on when shown");

    SyncFixture music(movie(0.0), true, MediaElementKind::AudioPlayer);
    music.play();
    music.player().set_hidden(true);
    music.step(0.1, 0.1);
    expect(near(music.player().state().position, 0.1, 1e-4), "a hidden audio player keeps playing");
}

void ends_and_loops() {
    // The sound ends half a second before the picture: the pacer clock takes over.
    FakeSourceSpec spec = movie(10.0, 1.0);
    spec.audio_duration = 0.5;
    SyncFixture f(spec);
    f.play();
    for (int i = 0; i < 9; ++i) {
        f.step(0.1, 0.1);
    }
    expect(near(f.player().state().position, 0.9, 1e-3) && near(f.picture(), 0.8, 0.11),
           "the video goes on after its sound ended");
    f.step(0.2, 0.2);
    expect(f.player().state().ended && count_kind(f.base.events, MediaEventKind::Ended) == 1,
           "the end is reached once");
    expect(f.player().play().has_value(), "replay");
    f.step(0.0, 0.0);
    expect(near(f.picture(), 0.0), "replay starts at the first picture");

    SyncFixture loop(movie(10.0, 1.0));
    loop.player().set_loop(true);
    loop.play();
    for (int i = 0; i < 13; ++i) {
        loop.step(0.1, 0.1);
    }
    loop.step(0.0, 0.0);
    expect(!has_kind(loop.base.events, MediaEventKind::Ended) &&
               loop.player().state().position < 0.5 && loop.player().state().playing &&
               loop.picture() < 0.5,
           "a loop decodes from the start again without onEnded");
}

void without_sound() {
    SyncFixture silent(movie(10.0), false);
    silent.play();
    silent.step(0.3, 0.0);
    expect(near(silent.player().state().position, 0.3) && near(silent.picture(), 0.3),
           "without a device the pacer clock drives the picture");

    SyncFixture lost(movie(10.0));
    lost.play();
    lost.step(0.1, 0.1);
    lost.audio.lose_device();
    lost.step(0.1, 0.0);
    lost.step(0.1, 0.0);
    expect(lost.player().state().playing && lost.player().state().position > 0.15 &&
               count_logs(lost.base.sink, "TESSERA_MEDIA_AUDIO_DEVICE_LOST") == 1,
           "a lost device leaves the video playing, reported once");

    SyncFixture busy(movie(10.0));
    busy.audio.fail_opens(hal::AudioOutputError::DeviceBusy);
    busy.play();
    busy.step(0.2, 0.0);
    expect(near(busy.player().state().position, 0.2) &&
               count_logs(busy.base.sink, "TESSERA_MEDIA_AUDIO_OUTPUT_UNAVAILABLE") == 1,
           "an unavailable device plays without sound, reported once");

    busy.audio.fail_opens(std::nullopt);
    expect(busy.player().pause().has_value() && busy.player().play().has_value(), "play again");
    expect(busy.audio.streams().size() == 1 && busy.audio.streams()[0]->running,
           "playing again tries the device again");
    busy.step(0.0, 0.0);
    busy.step(0.1, 0.1);
    expect(near(busy.player().state().position, 0.3, 1e-3) && near(busy.picture(), 0.3, 0.11),
           "and the sound joins at the position");

    SyncFixture muted(movie(10.0));
    muted.player().set_muted(true);
    muted.play();
    expect(muted.audio.streams()[0]->gain == 0.0f, "mute is a gain of 0");
    muted.step(0.1, 0.1);
    expect(near(muted.player().state().position, 0.1, 1e-4), "a muted device stays the clock");
    muted.player().set_muted(false);
    muted.player().set_volume(0.25);
    expect(muted.audio.streams()[0]->gain == 0.25f, "volume is the gain");
}

void autoplay_rule() {
    Fixture loud(MediaElementKind::Video, {.id = "auto"}, movie());
    loud.player->start_when_ready();
    expect(loud.player->mount().has_value(), "mount");
    expect(!loud.player->state().playing &&
               count_logs(loud.sink, "TESSERA_MEDIA_AUTOPLAY_BLOCKED") == 1 &&
               !last_of(loud.events, MediaEventKind::PlayingChange)->playing,
           "a source with sound does not start by itself");
    expect(loud.player->play().has_value() && loud.player->state().playing,
           "user intent starts it");
    Fixture muted(MediaElementKind::Video, {.id = "auto"}, movie());
    muted.player->set_muted(true);
    muted.player->start_when_ready();
    expect(muted.player->mount().has_value() && muted.player->state().playing,
           "a muted one starts at mount");
}

void sync_values_return_with_the_slot() {
    SyncFixture f(movie(10.0));
    f.play();
    const VideoFrame first = *f.player().current_frame();
    expect(f.player().frame_sync_value() == first.ready_value, "the first wait is the producer's");
    f.player().note_frame_sampled(first.ready_value + 2);
    expect(f.player().frame_sync_value() == first.ready_value + 2, "the renderer raises it");

    VideoFrameQueue queue;
    VideoFrameScheduler scheduler;
    VideoFrame frame = first;
    frame.epoch = 0;
    expect(queue.push(frame) == VideoPushResult::Queued && scheduler.update(queue, 0.0), "shown");
    scheduler.note_sampled(frame.ready_value + 5);
    scheduler.clear(queue);
    const std::optional<ReleasedFrame> released = queue.take_released();
    expect(released && released->slot == frame.slot &&
               released->fence_value == frame.ready_value + 5,
           "the slot goes back with the last value that sampled it");
    frame.epoch = 7;
    expect(queue.push(frame) == VideoPushResult::Stale, "another epoch is refused");
    queue.close();
    expect(queue.push(frame) == VideoPushResult::Closed, "a closed queue says so");
}

} // namespace

int main() {
    audio_is_the_master();
    early_frames_are_held();
    starvation_and_buffering();
    seek_starts_an_epoch();
    paused_player_is_idle();
    hidden_video_stops();
    ends_and_loops();
    without_sound();
    autoplay_rule();
    sync_values_return_with_the_slot();
    return finish();
}

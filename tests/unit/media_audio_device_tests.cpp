// SPDX-License-Identifier: MIT
//
// A playing source whose audio device goes away, comes back or changes (issue #1303): the position
// and the picture go on, the sound joins at its time without a play(), and nothing that is paused
// wakes for it.

#include "media_sync_test_support.hpp"

#include <algorithm>
#include <memory>
#include <span>
#include <vector>

using namespace media_sync_test;

namespace {

// Steps of 40 ms, the picture's own. Each one must move the position and the picture by one step.
bool runs_evenly(SyncFixture& f, int steps, double device = 0.04) {
    bool even = true;
    for (int i = 0; i < steps; ++i) {
        const double position = f.player().state().position;
        const double picture = f.picture();
        f.step(0.04, device);
        even = even && near(f.player().state().position - position, 0.04, 1e-3) &&
               near(f.picture() - picture, 0.04, 0.0401);
    }
    return even && f.player().video_stats().dropped_late == 0;
}

void the_default_device_changes() {
    SyncFixture f(movie(25.0, 20.0));
    f.play();
    f.step(0.01, 0.01); // from here on every step ends in the middle of a picture
    expect(runs_evenly(f, 10), "it plays");
    const std::size_t seeks = f.base.provider.counters().seeks;
    f.base.events.clear();
    f.audio.lose_device();
    f.audio.restore_device();
    expect(runs_evenly(f, 25), "the position and the picture go on as if nothing happened");
    const hal::ManualAudioStreamState& stream = *f.audio.streams()[0];
    expect(f.audio.streams().size() == 1 && stream.recoveries == 1 && stream.running,
           "the stream moved to the new device without a play()");
    expect(f.base.provider.counters().seeks == seeks &&
               count_logs(f.base.sink, "TESSERA_MEDIA_AUDIO") == 0 &&
               !has_kind(f.base.events, MediaEventKind::PlayingChange) &&
               !has_kind(f.base.events, MediaEventKind::Buffering),
           "without a seek, a word or an event");
    // The device is the clock again: when it stands still, so does the position.
    f.step(0.0, 0.0);
    const double position = f.player().state().position;
    f.step(0.04, 0.02);
    expect(near(f.player().state().position, position + 0.02, 1e-3), "the device is the clock");
}

void the_device_comes_back() {
    SyncFixture f(movie(25.0, 20.0));
    f.play();
    f.step(0.01, 0.01);
    expect(runs_evenly(f, 10), "it plays");
    f.audio.lose_device();
    expect(runs_evenly(f, 100, 0.0), "it goes on without a device");
    f.audio.restore_device();
    expect(runs_evenly(f, 25), "and when there is one again");
    expect(f.audio.streams()[0]->written_frames > 0 && f.audio.streams()[0]->underruns == 0,
           "the new device never runs dry");

    // Lost again while the sound was on its way back.
    f.audio.lose_device();
    expect(runs_evenly(f, 2, 0.0), "lost");
    f.audio.restore_device();
    expect(runs_evenly(f, 1, 0.0), "joining");
    f.audio.lose_device();
    expect(runs_evenly(f, 10, 0.0), "and lost again");
    f.audio.restore_device();
    expect(runs_evenly(f, 25) && f.audio.streams()[0]->recoveries == 3, "it still comes back");

    // A seek while there is none.
    f.audio.lose_device();
    f.step(0.04, 0.0);
    expect(f.player().seek(10.01).has_value(), "seek");
    f.step(0.0, 0.0);
    expect(near(f.picture(), 10.0) && runs_evenly(f, 10, 0.0), "a silent seek plays on");
    f.audio.restore_device();
    expect(runs_evenly(f, 25) && near(f.player().state().position, 11.41, 1e-3), "and joins");
}

// What the listener hears, checked at the seam: every sample carries its own source time. Eight
// frames are a millisecond.
void the_sound_joins_at_its_time() {
    struct Tape final : hal::AudioStream {
        explicit Tape(std::vector<float>& tape)
            : samples(tape) {}
        hal::AudioFormat format() const override {
            return {8000, 1};
        }
        std::size_t write(std::span<const float> in) override {
            samples.insert(samples.end(), in.begin(), in.end());
            return in.size();
        }
        std::size_t writable_frames() const override {
            return samples.size() < played + 1600 ? played + 1600 - samples.size() : 0;
        }
        void start() override {}
        void stop() override {}
        void flush() override {
            samples.clear();
            played = 0;
        }
        void set_gain(float) override {}
        hal::AudioClock clock() const override {
            return {played};
        }
        bool lost() const override {
            return is_lost;
        }
        bool recover() override {
            flush();
            is_lost = false;
            return true;
        }
        std::vector<float>& samples;
        std::uint64_t played = 0;
        bool is_lost = false;
    };
    struct Output final : hal::AudioOutput {
        std::expected<std::unique_ptr<hal::AudioStream>, hal::AudioOutputError>
        open(const hal::AudioStreamConfig&) override {
            auto stream = std::make_unique<Tape>(samples);
            tape = stream.get();
            return stream;
        }
        std::vector<float> samples;
        Tape* tape = nullptr;
    };
    // The next block either overlaps the place where the sound joins or starts after it.
    for (const double next : {1.05, 1.3}) {
        Output output;
        AudioTrack track;
        expect(track.open(output, {8000, 1}).has_value(), "open");
        track.set_playing(true);
        output.tape->is_lost = true;
        expect(track.take_lost() && !track.take_lost() && track.silent(), "lost once");
        track.follow(1.0, 0.2);
        expect(track.joining() && output.samples.size() == 1600, "the device starts with silence");
        output.tape->played = 400;
        track.follow(1.05, 0.2);
        expect(!track.silent() && track.masters_clock() && near(*track.position(), 1.05),
               "the clocks meet without a jump");
        output.tape->played = 800; // there is room for 0.1 s more
        std::vector<float> block(3200);
        double pts = next;
        for (int i = 0; i < 40; ++i) {
            for (std::size_t frame = 0; frame < block.size(); ++frame) {
                block[frame] = static_cast<float>(pts + static_cast<double>(frame) / 8000.0);
            }
            pts += static_cast<double>(track.write({pts, 0, block}).frames) / 8000.0;
            output.tape->played += 160;
        }
        bool on_time = output.samples.size() > 4800;
        for (std::size_t frame = 0; frame < output.samples.size(); ++frame) {
            const double due = 1.0 + static_cast<double>(frame) / 8000.0; // frame 0 was at 1.0
            const double expected = due < std::max(next, 1.2) - 5e-5 ? 0.0 : due;
            on_time = on_time && near(output.samples[frame], expected, 1e-3);
        }
        expect(on_time, "every sample is heard at its own time");
    }
}

void nothing_wakes_for_a_paused_player() {
    SyncFixture f(movie());
    f.play();
    f.step(0.1, 0.1);
    expect(f.player().pause().has_value(), "pause");
    f.audio.lose_device();
    f.audio.restore_device();
    expect(f.player().next_wake() == kInfiniteDuration, "a paused player needs no tick");
    const double position = f.player().state().position;
    f.play();
    for (int i = 0; i < 10; ++i) {
        f.step(0.04, 0.04);
    }
    expect(near(f.player().state().position, position + 0.4, 1e-3) &&
               f.audio.streams().back()->running && f.audio.streams().back()->played_frames > 0,
           "play finds the new device");

    // Sound alone ticks four times a second; it must not look like it ran out of data.
    SyncFixture music(movie(0.0, 20.0), true, MediaElementKind::AudioPlayer);
    music.play();
    music.step(0.25, 0.15);
    music.base.events.clear();
    music.audio.lose_device();
    for (int i = 0; i < 8; ++i) {
        music.step(0.25, 0.0);
    }
    expect(near(music.player().next_wake() - music.base.clock.now_seconds(), 0.25, 1e-6),
           "waiting for a device costs no extra tick");
    music.audio.restore_device();
    music.step(0.25, 0.0);
    expect(near(music.player().next_wake() - music.base.clock.now_seconds(), 0.05, 1e-6),
           "only matching the clocks does");
    for (int i = 0; i < 20; ++i) {
        music.step(0.05, 0.05);
    }
    expect(near(music.player().state().position, 3.4, 1e-3) &&
               !has_kind(music.base.events, MediaEventKind::Buffering),
           "and the position never stood still");
}

} // namespace

int main() {
    the_default_device_changes();
    the_device_comes_back();
    the_sound_joins_at_its_time();
    nothing_wakes_for_a_paused_player();
    return finish();
}

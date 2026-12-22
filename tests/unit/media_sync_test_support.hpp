// SPDX-License-Identifier: MIT
//
// A player with the fake decoder, the manual audio device and the manual clock (issue #1303).

#pragma once

#include "media_components_test_support.hpp"
#include "tessera/hal/manual_audio_output.hpp"

#include <cmath>

namespace media_sync_test {

using namespace media_components_test;
namespace hal = tessera::hal;

inline FakeSourceSpec movie(double frame_rate = 25.0, double duration = 4.0) {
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

inline bool near(double a, double b, double tolerance = 1e-6) {
    return std::fabs(a - b) <= tolerance;
}

} // namespace media_sync_test

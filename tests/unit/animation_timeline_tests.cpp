// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/timeline.hpp"

#include <array>
#include <cmath>
#include <limits>

namespace {

using tessera::ui::animation::Easing;
using tessera::ui::animation::EasingKind;
using tessera::ui::animation::fade;
using tessera::ui::animation::kNoTrack;
using tessera::ui::animation::ScalarTrack;
using tessera::ui::animation::segment;
using tessera::ui::animation::smoothstep;
using tessera::ui::animation::Timeline;
using tessera::ui::animation::TimeRange;
using tessera::ui::animation::TrackId;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "timeline: " << message << "\n";
        ++failures;
    }
    return condition;
}

bool near(double lhs, double rhs, double tolerance = 1e-9) {
    return std::abs(lhs - rhs) <= tolerance;
}

Easing linear() {
    return Easing{};
}

Easing ease_in() {
    return Easing{EasingKind::CubicBezier, 0.42f, 0.0f, 1.0f, 1.0f};
}

void envelope_helpers() {
    expect(near(segment(-1.0, 0.0, 2.0), 0.0), "segment starts at 0");
    expect(near(segment(1.0, 0.0, 2.0), 0.5), "segment is linear in the middle");
    expect(near(segment(3.0, 0.0, 2.0), 1.0), "segment ends at 1");
    expect(near(segment(1.0, 2.0, 2.0), 0.0), "an empty segment steps at b");
    expect(near(segment(2.0, 2.0, 2.0), 1.0), "an empty segment is 1 at b");

    expect(near(smoothstep(0.0), 0.0), "smoothstep starts at 0");
    expect(near(smoothstep(0.5), 0.5), "smoothstep is symmetric");
    expect(near(smoothstep(1.0), 1.0), "smoothstep ends at 1");
    expect(near(smoothstep(-1.0), 0.0), "smoothstep clamps below");
    expect(near(smoothstep(2.0), 1.0), "smoothstep clamps above");

    expect(near(fade(0.5, 0.0, 1.0, 0.5, 0.5), 1.0), "fade holds in the middle");
    expect(near(fade(0.25, 0.0, 1.0, 0.5, 0.5), 0.5), "fade ramps in");
    expect(near(fade(0.75, 0.0, 1.0, 0.5, 0.5), 0.5), "fade ramps out");
    expect(near(fade(-1.0, 0.0, 1.0, 0.5, 0.5), 0.0), "fade is 0 before the window");
    expect(near(fade(2.0, 0.0, 1.0, 0.5, 0.5), 0.0), "fade is 0 after the window");
    expect(near(fade(0.5, 0.0, 1.0, 0.0, 0.0), 1.0), "fade without spans is a hold");
}

void track_sampling() {
    Timeline timeline(2.0);
    expect(near(timeline.sample(kNoTrack), 0.0), "kNoTrack samples 0");
    expect(near(timeline.sample(99), 0.0), "an unknown id samples 0");

    const TrackId id = timeline.add_track(ScalarTrack{{0.0, 1.0}, 10.0, 20.0, linear()});
    expect(id == 1, "track ids start at 1");
    expect(timeline.track_count() == 1, "one track");
    expect(timeline.track(id) != nullptr, "a track id resolves");

    timeline.seek(0.0);
    expect(near(timeline.sample(id), 10.0), "a track holds from at its start");
    timeline.seek(0.5);
    expect(near(timeline.sample(id), 15.0), "a linear track interpolates");
    timeline.seek(1.0);
    expect(near(timeline.sample(id), 20.0), "a track holds to at its end");
    timeline.seek(2.0);
    expect(near(timeline.sample(id), 20.0), "a track holds to after its end");

    const TrackId curved = timeline.add_track(ScalarTrack{{0.0, 1.0}, 0.0, 10.0, ease_in()});
    timeline.seek(0.5);
    expect(timeline.sample(curved) < 5.0, "ease-in is below the arithmetic midpoint");
    expect(timeline.sample(curved) > 0.0, "ease-in is above the start");

    const TrackId reversed = timeline.add_track(ScalarTrack{{2.0, 1.0}, 0.0, 10.0, linear()});
    timeline.seek(1.5);
    expect(near(timeline.sample(reversed), 5.0), "a reversed range is normalized");
}

void staggering() {
    Timeline timeline(3.0);
    const std::array<TimeRange, 3> windows{TimeRange{0.0, 1.0}, TimeRange{1.0, 2.0},
                                           TimeRange{2.0, 3.0}};
    const auto ids = timeline.stagger(windows, 0.0, 30.0, linear());
    expect(ids.size() == 3, "one id per window");
    expect(ids[0] != ids[1] && ids[1] != ids[2], "staggered ids are distinct");

    timeline.seek(1.5);
    expect(near(timeline.sample(ids[0]), 30.0), "the first track finished");
    expect(near(timeline.sample(ids[1]), 15.0), "the second track is mid-way");
    expect(near(timeline.sample(ids[2]), 0.0), "the third track has not started");
}

void playback() {
    Timeline timeline(1.0);
    expect(!timeline.tick(0.1), "an unplayed timeline does not advance");
    expect(near(timeline.time(), 0.0), "time stays at 0");

    timeline.play();
    expect(timeline.tick(0.25), "playing advances");
    expect(near(timeline.time(), 0.25), "time advanced by dt");

    timeline.set_rate(2.0);
    timeline.tick(0.25);
    expect(near(timeline.time(), 0.75), "the rate scales dt");

    timeline.tick(std::numeric_limits<double>::quiet_NaN());
    timeline.tick(-1.0);
    expect(near(timeline.time(), 0.75), "non-finite and negative dt change nothing");

    expect(!timeline.tick(1.0), "a non-looping timeline stops at the end");
    expect(near(timeline.time(), 1.0), "time clamps to the duration");
    expect(!timeline.playing(), "it is no longer playing");

    timeline.play();
    expect(near(timeline.time(), 0.0), "play at the end restarts");

    timeline.seek(10.0);
    expect(near(timeline.time(), 1.0), "seek clamps to the duration");
    timeline.seek(-10.0);
    expect(near(timeline.time(), 0.0), "seek clamps to 0");
}

void looping() {
    Timeline timeline(1.0);
    timeline.set_loop(true);
    timeline.play();
    timeline.seek(0.9);
    timeline.tick(0.3);
    expect(near(timeline.time(), 0.2, 1e-9), "a loop wraps around");
    expect(timeline.playing(), "a loop keeps playing");
}

void poster_and_reduced_motion() {
    Timeline timeline(2.0);
    timeline.set_poster(1.5);
    expect(near(timeline.poster(), 1.5), "the poster time is set");
    timeline.set_poster(10.0);
    expect(near(timeline.poster(), 2.0), "the poster time clamps");

    timeline.set_poster(1.5);
    timeline.play();
    timeline.set_reduced_motion(true);
    expect(timeline.reduced_motion(), "reduced motion is on");
    expect(near(timeline.time(), 1.5), "reduced motion seeks the poster");
    expect(!timeline.playing(), "reduced motion pauses");

    timeline.set_reduced_motion(false);
    expect(!timeline.reduced_motion(), "reduced motion can be turned off");
    expect(near(timeline.time(), 1.5), "turning it off keeps the time");
}

} // namespace

int main() {
    envelope_helpers();
    track_sampling();
    staggering();
    playback();
    looping();
    poster_and_reduced_motion();
    return failures == 0 ? 0 : 1;
}

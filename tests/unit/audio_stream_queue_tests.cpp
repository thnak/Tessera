// SPDX-License-Identifier: MIT
//
// The buffer and clock a device stream is built on (issue #1303), with the test as the device: the
// ring wraps, the clock runs between two reports but never past what the device got and never back,
// a stop freezes it, a flush restarts it, and a gain change is ramped.

#include "audio_stream_queue.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cmath>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace {

namespace hal = tessera::hal;

int failures = 0;

void expect(bool condition, std::string_view what) {
    if (!condition) {
        tessera::testing::err() << "FAIL: audio_stream_queue: " << what << "\n";
        ++failures;
    }
}

// 1000 frames per second, two channels, a buffer of 100 frames: one frame is one millisecond.
hal::AudioStreamConfig config() {
    return {{1000, 2}, 0.1};
}

std::vector<float> ramp(std::size_t frames, float first) {
    std::vector<float> samples;
    for (std::size_t frame = 0; frame < frames; ++frame) {
        samples.push_back(first + static_cast<float>(frame));
        samples.push_back(-(first + static_cast<float>(frame)));
    }
    return samples;
}

std::size_t pull(hal::AudioStreamQueue& queue, std::size_t frames, std::vector<float>& out) {
    out.assign(frames * 2, 0.0f);
    return queue.pull(queue.command().generation, out);
}

void the_ring_wraps() {
    hal::AudioStreamQueue queue(config());
    std::vector<float> out;
    expect(queue.write(ramp(80, 0)) == 80 && queue.writable_frames() == 20, "80 frames fit");
    expect(pull(queue, 50, out) == 50 && out[98] == 49.0f && out[99] == -49.0f, "in order");
    expect(queue.write(ramp(90, 80)) == 70, "a full buffer takes what fits");
    expect(pull(queue, 200, out) == 100, "everything comes out");
    bool ordered = true;
    for (std::size_t frame = 0; frame < 100; ++frame) {
        ordered = ordered && out[frame * 2] == static_cast<float>(50 + frame);
    }
    expect(ordered, "across the wrap too");
}

void the_clock_follows_the_reports() {
    hal::AudioStreamQueue queue(config());
    std::vector<float> out;
    const std::uint64_t generation = queue.command().generation;
    queue.start();
    (void)queue.write(ramp(100, 0));
    expect(queue.clock(5.0).played_frames == 0, "nothing is heard before the device starts");
    (void)pull(queue, 60, out);
    queue.report(generation, 0, 10.0);
    expect(queue.clock(10.0205).played_frames == 20, "it runs between two reports");
    expect(queue.clock(11.0).played_frames == 60, "but not past what the device got");
    queue.report(generation, 40, 11.0);
    expect(queue.clock(11.0).played_frames == 60, "and never back");

    queue.stop(11.0);
    expect(queue.clock(20.0).played_frames == 60, "a stopped stream stands still");
    queue.report(generation, 60, 12.0);
    expect(queue.clock(20.0).played_frames == 60, "a report that crossed the stop is ignored");
    queue.start();
    (void)pull(queue, 40, out);
    expect(queue.clock(30.0).played_frames == 60, "a restart waits for the device");
    queue.report(generation, 60, 30.0);
    expect(queue.clock(30.0105).played_frames == 70, "and goes on from where it stood");

    queue.flush();
    expect(queue.clock(30.02).played_frames == 0 && queue.writable_frames() == 100,
           "a flush restarts the clock and empties the buffer");
    queue.report(generation, 90, 30.03);
    std::vector<float> old(20);
    expect(queue.clock(30.04).played_frames == 0 && queue.pull(generation, old) == 0,
           "the old generation has no say");
}

void a_replaced_device_goes_on() {
    hal::AudioStreamQueue queue(config());
    std::vector<float> out;
    const std::uint64_t generation = queue.command().generation;
    queue.start();
    (void)queue.write(ramp(100, 0));
    (void)pull(queue, 40, out);
    queue.report(generation, 10, 1.0);
    queue.skip_submitted(generation);
    expect(queue.clock(1.0).played_frames == 40, "what the old device held counts as heard");
    (void)pull(queue, 30, out);
    queue.report(generation, 40 + 5, 2.0);
    expect(queue.clock(2.0).played_frames == 45, "the new device counts on top");
    queue.mark_lost();
    expect(queue.lost() && queue.writable_frames() == 0 && queue.write(ramp(1, 0)) == 0 &&
               queue.clock(9.0).played_frames == 45,
           "a lost stream takes nothing and stands still");
}

void a_lost_stream_recovers() {
    hal::AudioStreamQueue queue(config());
    std::vector<float> out;
    queue.offer_endpoint();
    expect(queue.recover() && !queue.lost(), "nothing to recover from");
    queue.start();
    (void)queue.write(ramp(100, 0));
    (void)pull(queue, 40, out);
    queue.mark_lost();
    expect(!queue.recover() && queue.command().queued_frames == 0,
           "no endpoint yet, and the old sound is dropped");
    queue.offer_endpoint();
    expect(queue.lost(), "an endpoint alone changes nothing: the owner has to see the loss");
    const std::uint64_t old = queue.command().generation;
    expect(queue.recover() && !queue.lost() && queue.clock(9.0).played_frames == 0 &&
               queue.command().generation != old && queue.command().running &&
               queue.write(ramp(200, 0)) == 100,
           "the owner starts over, still running");
    queue.mark_lost();
    queue.offer_endpoint();
    queue.mark_lost();
    expect(!queue.recover(), "an endpoint that went away again is no offer");
}

void a_gain_change_is_ramped() {
    hal::AudioStreamQueue queue(config());
    const std::vector<float> ones(200, 1.0f);
    std::vector<float> out;
    queue.set_gain(0.5f);
    (void)queue.write(ones);
    (void)pull(queue, 5, out);
    expect(out[0] == 0.5f, "the first sound starts at its gain");
    queue.set_gain(0.0f);
    (void)pull(queue, 50, out);
    float largest_step = 0.5f - out[0];
    for (std::size_t frame = 1; frame < 50; ++frame) {
        largest_step = std::fmax(largest_step, out[frame * 2 - 2] - out[frame * 2]);
    }
    expect(largest_step > 0.0f && largest_step < 0.11f && out[98] == 0.0f,
           "a mute fades over 10 ms instead of clicking");
}

} // namespace

int main() {
    the_ring_wraps();
    the_clock_follows_the_reports();
    a_replaced_device_goes_on();
    a_lost_stream_recovers();
    a_gain_change_is_ramped();
    return failures == 0 ? 0 : 1;
}

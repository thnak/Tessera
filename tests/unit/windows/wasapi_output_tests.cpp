// SPDX-License-Identifier: MIT
//
// The WASAPI output on the machine's default device (issue #1303, Windows): the clock runs at the
// speed of the wall clock, stands still while the stream is stopped or starved, restarts with a
// flush and survives a change of the endpoint. Plays a tone at 1% of full scale for a few seconds.
// Skips on a machine without an audio device.

#include "../../../src/platform/windows/worker_set.hpp"
#include "tessera/hal/platform_audio_output.hpp"
#include "tessera/testing/err_stream.hpp"
#include "wasapi_stream.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string_view>
#include <thread>
#include <vector>

namespace {

namespace hal = tessera::hal;
namespace windows = tessera::platform::windows;

constexpr std::uint32_t kRate = 44100; // not the usual mix rate, so the engine has to resample

int failures = 0;

void expect(bool condition, std::string_view what) {
    if (!condition) {
        tessera::testing::err() << "FAIL: wasapi_output: " << what << "\n";
        ++failures;
    }
}

double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}
void sleep_ms(int milliseconds) {
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

// Keeps a stream full of a quiet 440 Hz tone.
struct Tone {
    std::uint64_t written = 0;

    std::vector<float> next(std::size_t frames) const {
        std::vector<float> samples(frames * 2);
        for (std::size_t frame = 0; frame < frames; ++frame) {
            const double at = static_cast<double>(written + frame) / kRate;
            const auto value = static_cast<float>(0.01 * std::sin(2.0 * 3.14159265 * 440.0 * at));
            samples[frame * 2] = value;
            samples[frame * 2 + 1] = value;
        }
        return samples;
    }
    void feed(hal::AudioStream& stream) {
        written += stream.write(next(stream.writable_frames()));
    }
    void feed(hal::AudioStreamQueue& queue) {
        written += queue.write(next(queue.writable_frames()));
    }
};

double seconds(std::uint64_t frames) {
    return static_cast<double>(frames) / kRate;
}

void plays_in_real_time(hal::AudioStream& stream, Tone& tone) {
    std::uint64_t last = stream.clock().played_frames;
    const std::uint64_t first = last;
    const double start = now();
    bool monotonic = true;
    double worst = 0.0;
    while (now() - start < 1.5) {
        tone.feed(stream);
        const std::uint64_t played = stream.clock().played_frames;
        monotonic = monotonic && played >= last && played <= tone.written;
        last = played;
        worst = std::max(worst, std::fabs(seconds(played - first) - (now() - start)));
        sleep_ms(5);
    }
    tessera::testing::out() << "wasapi_output: worst clock distance " << worst * 1000.0 << " ms\n";
    expect(monotonic, "the clock never goes back and never passes what was written");
    expect(worst < 0.06, "the clock runs in real time");
}

int stream_contract() {
    const std::unique_ptr<hal::AudioOutput> output = hal::create_audio_output();
    auto opened = output->open({{kRate, 2}, 0.2});
    expect(opened.has_value(), "open");
    hal::AudioStream& stream = **opened;
    Tone tone;
    tone.feed(stream);
    expect(tone.written == kRate / 5 && stream.writable_frames() == 0, "0.2 s are buffered");
    sleep_ms(50);
    expect(stream.clock().played_frames == 0, "nothing plays before the start");
    stream.start();
    const double start = now();
    while (stream.clock().played_frames == 0 && !stream.lost() && now() - start < 5.0) {
        sleep_ms(2);
    }
    if (stream.lost()) {
        tessera::testing::out() << "wasapi_output: skipped (no audio device)\n";
        return 77;
    }
    tessera::testing::out() << "wasapi_output: first sound after " << (now() - start) * 1000.0
                            << " ms\n";
    plays_in_real_time(stream, tone);

    stream.stop();
    const std::uint64_t stopped = stream.clock().played_frames;
    sleep_ms(300);
    expect(stream.clock().played_frames == stopped, "a stopped clock stands still");
    stream.start();
    sleep_ms(60); // the device may still finish the few milliseconds the frozen clock is ahead of
    plays_in_real_time(stream, tone);

    // Starve it, past the point where the device itself is stopped.
    sleep_ms(1200);
    expect(stream.clock().played_frames == tone.written, "a starved clock stops at the last frame");
    tone.feed(stream);
    const double refill = now();
    while (stream.clock().played_frames < tone.written && now() - refill < 2.0) {
        sleep_ms(1);
    }
    const double took = now() - refill;
    expect(took > 0.19 && took < 0.35, "the next 0.2 s take 0.2 s");

    tone.feed(stream);
    stream.flush();
    expect(stream.clock().played_frames == 0 && stream.writable_frames() == kRate / 5,
           "a flush restarts the clock at once");
    tone.written = 0;
    tone.feed(stream);
    sleep_ms(100);
    plays_in_real_time(stream, tone);
    return 0;
}

// The same thread body, with the test in the place of the endpoint notification.
void follows_an_endpoint_change() {
    windows::WorkerSet workers;
    auto state =
        std::make_shared<windows::WasapiStreamState>(hal::AudioStreamConfig{{kRate, 2}, 0.2});
    workers.run([state] { windows::run_wasapi_stream(state); });
    state->queue.start();
    state->wake();
    Tone tone;
    const double start = now();
    unsigned changes = 0;
    std::uint64_t at_change = 0;
    while (now() - start < 1.5) {
        tone.feed(state->queue);
        if (state->dry.load()) {
            state->wake();
        }
        if (changes == 0 && now() - start > 0.6) {
            at_change = state->queue.clock(now()).played_frames;
            state->endpoint_changed.store(true);
            state->wake();
            ++changes;
        }
        sleep_ms(5);
    }
    const std::uint64_t played = state->queue.clock(now()).played_frames;
    expect(state->endpoints_opened.load() == 2, "the new default endpoint is opened");
    expect(!state->queue.lost() && at_change > 0 && seconds(played - at_change) > 0.6 &&
               played <= tone.written,
           "and playback goes on there");
    state->queue.close();
    state->wake();
}

} // namespace

int main() {
    const int result = stream_contract();
    if (result == 77) {
        return 0;
    }
    follows_an_endpoint_change();
    if (failures == 0) {
        tessera::testing::out() << "wasapi_output: ok\n";
    }
    return failures == 0 ? 0 : 1;
}

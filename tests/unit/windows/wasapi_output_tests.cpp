// SPDX-License-Identifier: MIT
//
// The WASAPI output on the machine's default device (issue #1303, Windows): the clock runs at the
// speed of the wall clock, stands still while the stream is stopped or starved, restarts with a
// flush, and a stream finds its next endpoint by itself. Plays a tone at 1% of full scale for a few
// seconds. Skips on a machine without an audio device.
//
// The system's own notification needs a person who unplugs something; here the test announces the
// change, and a function that finds no endpoint stands for a machine without one.

#include "../../../src/platform/worker_set.hpp"
#include "tessera/hal/platform_audio_output.hpp"
#include "tessera/testing/err_stream.hpp"
#include "wasapi_stream.hpp"

#include <algorithm>
#include <atomic>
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

std::atomic<unsigned> refusals{0};
std::expected<std::unique_ptr<windows::WasapiClient>, HRESULT>
no_endpoint(IMMDeviceEnumerator&, const hal::AudioFormat&, HANDLE) {
    ++refusals;
    return std::unexpected(HRESULT_FROM_WIN32(ERROR_NOT_FOUND));
}

// The same thread body, with the test in the place of the notification and of the player.
struct Stream {
    std::shared_ptr<windows::WasapiStreamState> state =
        std::make_shared<windows::WasapiStreamState>(hal::AudioStreamConfig{{kRate, 2}, 0.2});
    tessera::platform::WorkerSet workers;
    Tone tone;
    unsigned recoveries = 0;

    explicit Stream(windows::OpenEndpoint open = &windows::WasapiClient::open) {
        state->open_endpoint.store(open);
        workers.run([state = state] { windows::run_wasapi_stream(state); });
        state->queue.start();
        state->wake();
    }
    ~Stream() {
        state->queue.close();
        state->wake();
    }
    Stream(const Stream&) = delete;
    Stream& operator=(const Stream&) = delete;

    void announce_change() const {
        state->endpoint_changed.store(true);
        state->wake();
    }
    // A player's tick every few milliseconds.
    void run(double duration) {
        const double end = now() + duration;
        while (now() < end) {
            if (state->queue.lost() && state->queue.recover()) {
                ++recoveries;
                tone.written = 0;
                state->wake();
            }
            const std::uint64_t before = tone.written;
            tone.feed(state->queue);
            if (tone.written > before && state->dry.load()) {
                state->wake();
            }
            sleep_ms(5);
        }
    }
    [[nodiscard]] double played() const {
        return seconds(state->queue.clock(now()).played_frames);
    }
};

void follows_an_endpoint_change() {
    Stream stream;
    stream.run(0.6);
    expect(stream.played() > 0.3, "it plays");
    stream.announce_change();
    const double changed = now();
    while (!stream.state->queue.lost() && now() - changed < 1.0) {
        sleep_ms(1);
    }
    const double noticed = now() - changed;
    expect(noticed < 0.1, "the player learns at once, not when the next endpoint is open");
    while (!stream.state->queue.recover() && now() - changed < 5.0) {
        sleep_ms(1);
    }
    stream.tone.written = 0;
    tessera::testing::out() << "wasapi_output: lost after " << noticed * 1000.0
                            << " ms, the next endpoint after " << (now() - changed) * 1000.0
                            << " ms\n";
    stream.run(0.8);
    expect(stream.state->endpoints_opened.load() == 2 && !stream.state->queue.lost() &&
               stream.played() > 0.5,
           "and the sound goes on there");

    // Stopped while the endpoint changes: nothing is lost, and nothing is opened before the start.
    stream.run(0.05);
    stream.state->queue.stop(now());
    stream.state->wake();
    sleep_ms(50);
    const double held = stream.played();
    stream.state->endpoint_changed.store(true);
    sleep_ms(200);
    expect(stream.state->endpoints_opened.load() == 2, "a stopped stream opens nothing");
    stream.state->queue.start();
    stream.state->wake();
    stream.run(0.6);
    expect(stream.state->endpoints_opened.load() == 3 && stream.recoveries == 0 &&
               stream.played() > held + 0.3,
           "it starts on the new endpoint with what it had");
}

void waits_for_an_endpoint() {
    Stream stream;
    stream.run(0.4);
    stream.state->open_endpoint.store(&no_endpoint);
    stream.announce_change();
    stream.run(1.5);
    expect(stream.state->queue.lost() && stream.recoveries == 0, "the last endpoint is gone");
    const unsigned tries = refusals.load();
    expect(tries > 1 && tries < 15, "the system gets a second to name the next one");
    stream.run(0.5);
    expect(refusals.load() == tries, "and then nobody looks any more");
    stream.state->open_endpoint.store(&windows::WasapiClient::open);
    stream.announce_change();
    stream.run(0.8);
    expect(stream.recoveries == 1 && stream.played() > 0.4, "an announced endpoint is used");

    refusals = 0;
    Stream silent(&no_endpoint);
    sleep_ms(500);
    // Twice when the thread was already looking as the start woke it.
    expect(silent.state->queue.lost() && refusals.load() <= 2,
           "a machine without a device says so at once and then sleeps");
    silent.state->open_endpoint.store(&windows::WasapiClient::open);
    silent.announce_change();
    silent.run(0.8);
    expect(silent.recoveries == 1 && silent.played() > 0.4, "until it gets its first one");
}

} // namespace

int main() {
    const int result = stream_contract();
    if (result == 77) {
        return 0;
    }
    follows_an_endpoint_change();
    waits_for_an_endpoint();
    if (failures == 0) {
        tessera::testing::out() << "wasapi_output: ok\n";
    }
    return failures == 0 ? 0 : 1;
}

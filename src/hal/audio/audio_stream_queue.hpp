// SPDX-License-Identifier: MIT
//
// The platform-neutral half of a device stream (issue #1303): the bounded sample buffer between
// `AudioStream::write` and the device thread, the gain ramp, and the clock the UI thread reads
// between two reports of the device. A backend adds the device itself.
//
// Every seek starts a new generation. The device thread names the generation it works for, so what
// it still does for the old one is ignored, and the clock answers 0 as soon as `flush` returns.
//
// Thread-safe. The lock covers copies of at most one buffer. Times are seconds on the steady clock.

#pragma once

#include "tessera/hal/audio_output.hpp"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <vector>

namespace tessera::hal {

class AudioStreamQueue {
public:
    explicit AudioStreamQueue(const AudioStreamConfig& config);

    // --- AudioStream side ----------------------------------------------------------------------
    [[nodiscard]] const AudioFormat& format() const noexcept {
        return format_;
    }
    [[nodiscard]] std::size_t write(std::span<const float> interleaved);
    [[nodiscard]] std::size_t writable_frames() const;
    void start();
    void stop(double now);
    void flush();
    void set_gain(float gain);
    void close();
    [[nodiscard]] AudioClock clock(double now) const;
    [[nodiscard]] bool lost() const;
    // Starts over on the endpoint the device side has offered; false while there is none.
    [[nodiscard]] bool recover();

    // --- device side ---------------------------------------------------------------------------
    struct Command {
        std::uint64_t generation = 0;
        std::size_t queued_frames = 0;
        bool running = false;
        bool closed = false;
    };
    [[nodiscard]] Command command() const;
    // Moves up to `out`'s whole frames to the device and returns how many; 0 for an old generation.
    [[nodiscard]] std::size_t pull(std::uint64_t generation, std::span<float> out);
    // The device has played `heard_frames` of this generation at `now` and goes on.
    void report(std::uint64_t generation, std::uint64_t heard_frames, double now);
    // The device was replaced: what it still held is not going to be heard, so count it as heard.
    void skip_submitted(std::uint64_t generation);
    [[nodiscard]] std::uint64_t submitted_frames() const;
    // The endpoint is gone. What was queued is dropped, and the owner has to `recover`.
    void mark_lost();
    // An endpoint is open and waits for the owner. Nothing to do for a stream that was not lost.
    void offer_endpoint();

private:
    [[nodiscard]] std::uint64_t clock_locked(double now) const;
    void flush_locked();

    mutable std::mutex mutex_;
    AudioFormat format_;
    std::vector<float> samples_;
    std::size_t capacity_ = 0; // frames
    std::size_t head_ = 0;     // frames
    std::size_t queued_ = 0;   // frames
    std::uint64_t generation_ = 0;
    std::uint64_t submitted_ = 0;
    // The last report, and whether the device is still advancing from it.
    std::uint64_t heard_ = 0;
    double heard_at_ = 0.0;
    bool advancing_ = false;
    // The clock never goes back between two flushes, whatever the reports say.
    mutable std::uint64_t reported_ = 0;
    float gain_ = 1.0f;
    float ramp_gain_ = 1.0f;
    float ramp_step_ = 1.0f;
    bool running_ = false;
    bool closed_ = false;
    bool lost_ = false;
    bool offered_ = false; // lost, but there is an endpoint again
};

} // namespace tessera::hal

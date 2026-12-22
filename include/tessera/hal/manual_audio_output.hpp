// SPDX-License-Identifier: MIT
//
// The deterministic audio device (issue #1303): `ManualAudioOutput` implements the
// `audio_output.hpp` seam with a device clock the test advances. No thread, no sound, no wall
// clock. A starved device plays silence without moving the clock, exactly as the seam requires, so
// an underrun is reproducible.

#pragma once

#include "tessera/hal/audio_output.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace tessera::hal {

// What a test reads about one stream. It outlives the stream, so a close is observable.
struct ManualAudioStreamState {
    AudioStreamConfig config;
    std::uint64_t written_frames = 0; // since the last flush
    std::uint64_t played_frames = 0;  // since the last flush, latency-corrected
    double carry_frames = 0.0;        // the fraction of a frame left by the last advance
    bool running = false;
    bool lost = false;
    bool recoverable = false; // lost, but there is an endpoint again
    bool closed = false;
    float gain = 1.0f;
    std::size_t starts = 0;
    std::size_t stops = 0;
    std::size_t flushes = 0;
    std::size_t underruns = 0; // advances that wanted more frames than were queued
    std::size_t recoveries = 0;
};

class ManualAudioOutput final : public AudioOutput {
public:
    ManualAudioOutput() = default;

    [[nodiscard]] std::expected<std::unique_ptr<AudioStream>, AudioOutputError>
    open(const AudioStreamConfig& config) override;

    // Plays `seconds` of device time on every running stream.
    void advance(double seconds);
    // The next opens fail with `error` (null restores them).
    void fail_opens(std::optional<AudioOutputError> error) noexcept {
        open_error_ = error;
    }
    // The endpoint disappears: every open stream reports `lost()`, and so does a new one.
    void lose_device();
    // There is an endpoint again. A lost stream plays once its owner calls `recover()`. Right after
    // `lose_device()` this is a change of the default endpoint.
    void restore_device();

    // Every stream opened so far, in open order.
    [[nodiscard]] std::span<const std::shared_ptr<ManualAudioStreamState>>
    streams() const noexcept {
        return streams_;
    }

private:
    std::vector<std::shared_ptr<ManualAudioStreamState>> streams_;
    std::optional<AudioOutputError> open_error_;
    bool absent_ = false;
};

} // namespace tessera::hal

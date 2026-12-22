// SPDX-License-Identifier: MIT
//
// The audio output seam (issue #1303, ADR-138 section 6): what a platform implements so the media
// engine can play PCM and read the device clock that masters A/V sync. A backend (WASAPI,
// PipeWire, AudioTrack) opens one stream per player; no OS handle or COM type crosses this header.
//
// Threads. `write` and `writable_frames` are called from one producer (decode) thread at a time;
// everything else from the UI thread. `write` and `flush` are never concurrent: the caller
// (`ui::media::AudioTrack`) serializes them, `recover` too. `clock` and `lost` may run beside a
// `write`. No call blocks on the device: a backend owns its device thread and a ring between it and
// `write`.
//
// Samples are interleaved 32-bit float. A backend that needs another device format converts and
// resamples itself, so a source never fails for a sample-rate mismatch.

#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <span>

namespace tessera::hal {

struct AudioFormat {
    std::uint32_t sample_rate = 48000;
    std::uint32_t channels = 2;

    [[nodiscard]] friend bool operator==(const AudioFormat&, const AudioFormat&) = default;
};

// Bounds a backend may rely on; `valid_audio_format` is checked before `AudioOutput::open`.
inline constexpr std::uint32_t kMinAudioSampleRate = 8000;
inline constexpr std::uint32_t kMaxAudioSampleRate = 192000;
inline constexpr std::uint32_t kMaxAudioChannels = 8;

[[nodiscard]] constexpr bool valid_audio_format(const AudioFormat& format) noexcept {
    return format.sample_rate >= kMinAudioSampleRate && format.sample_rate <= kMaxAudioSampleRate &&
           format.channels > 0 && format.channels <= kMaxAudioChannels;
}

enum class AudioOutputError : std::uint8_t {
    NoDevice,          // no render endpoint is present
    UnsupportedFormat, // the format is out of range or the device cannot be fed from it
    DeviceBusy,        // another application holds the device exclusively
    Backend,           // the platform API failed
};

// The device position. `played_frames` counts the frames of this stream the listener has heard
// since the last `flush` (or since `open`): the backend subtracts its device latency, so the value
// is what the picture has to match. It never decreases between flushes, stands still while the
// stream is stopped or starved, and never exceeds the frames written.
struct AudioClock {
    std::uint64_t played_frames = 0;
};

class AudioStream {
public:
    AudioStream() = default;
    virtual ~AudioStream() = default;
    AudioStream(const AudioStream&) = delete;
    AudioStream& operator=(const AudioStream&) = delete;

    [[nodiscard]] virtual AudioFormat format() const = 0;

    // Queues whole frames from `interleaved` and returns how many were taken; fewer than offered
    // when the buffer is full, never blocking. The producer keeps the rest and tries again.
    [[nodiscard]] virtual std::size_t write(std::span<const float> interleaved) = 0;
    [[nodiscard]] virtual std::size_t writable_frames() const = 0;

    // Starts or resumes, and pauses, the device. Queued frames survive a `stop`. A stopped stream
    // must let the device sleep: no periodic wake-up (ADR-019).
    virtual void start() = 0;
    virtual void stop() = 0;
    // Drops every queued frame and restarts `played_frames` at 0 (a seek).
    virtual void flush() = 0;
    // Linear gain, 0..1. The backend ramps it, so a mute does not click.
    virtual void set_gain(float gain) = 0;

    [[nodiscard]] virtual AudioClock clock() const = 0;
    // True once the endpoint is gone: unplugged, disabled, reset, or no longer the default one. It
    // is reported before the backend opens the next one, takes nothing more and drops what was
    // queued; the clock stands still. It stays true until `recover` succeeds.
    [[nodiscard]] virtual bool lost() const = 0;
    // Moves a lost stream to the endpoint that is the default now. True when there is one: the
    // stream is then as after a `flush`, with its gain, and still started when it was. False while
    // there is none, or from a backend that cannot do it. Cheap enough for every tick. A backend
    // learns of a new endpoint from the system's notifications, never by polling.
    [[nodiscard]] virtual bool recover() {
        return false;
    }
};

struct AudioStreamConfig {
    AudioFormat format;
    // How much audio the stream buffers ahead of the device. Bounds both memory and the time a
    // decoder may fall behind before the sound breaks up.
    double buffer_seconds = 0.2;
};

class AudioOutput {
public:
    AudioOutput() = default;
    virtual ~AudioOutput() = default;
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    // Opens a stopped stream on the default endpoint. UI thread; must not wait for the device (a
    // backend that needs time returns a stream whose clock starts late). A backend that can
    // `recover` succeeds without an endpoint and returns a stream that is `lost`.
    [[nodiscard]] virtual std::expected<std::unique_ptr<AudioStream>, AudioOutputError>
    open(const AudioStreamConfig& config) = 0;
};

} // namespace tessera::hal

// SPDX-License-Identifier: MIT

#include "tessera/hal/manual_audio_output.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::hal {
namespace {

class ManualAudioStream final : public AudioStream {
public:
    explicit ManualAudioStream(std::shared_ptr<ManualAudioStreamState> state)
        : state_(std::move(state)) {}
    ~ManualAudioStream() override {
        state_->running = false;
        state_->closed = true;
    }

    [[nodiscard]] AudioFormat format() const override {
        return state_->config.format;
    }

    [[nodiscard]] std::size_t write(std::span<const float> interleaved) override {
        const std::size_t offered = interleaved.size() / state_->config.format.channels;
        const std::size_t taken = std::min(offered, writable_frames());
        state_->written_frames += taken;
        return taken;
    }

    [[nodiscard]] std::size_t writable_frames() const override {
        if (state_->lost) {
            return 0;
        }
        const auto capacity = static_cast<std::uint64_t>(
            state_->config.buffer_seconds * static_cast<double>(state_->config.format.sample_rate));
        const std::uint64_t queued = state_->written_frames - state_->played_frames;
        return queued >= capacity ? 0 : static_cast<std::size_t>(capacity - queued);
    }

    void start() override {
        if (!state_->running) {
            state_->running = true;
            ++state_->starts;
        }
    }
    void stop() override {
        if (state_->running) {
            state_->running = false;
            ++state_->stops;
        }
    }
    void flush() override {
        state_->written_frames = 0;
        state_->played_frames = 0;
        state_->carry_frames = 0.0;
        ++state_->flushes;
    }
    void set_gain(float gain) override {
        state_->gain = gain;
    }
    [[nodiscard]] AudioClock clock() const override {
        return AudioClock{state_->played_frames};
    }
    [[nodiscard]] bool lost() const override {
        return state_->lost;
    }
    [[nodiscard]] bool recover() override {
        if (state_->lost && state_->recoverable) {
            state_->lost = false;
            state_->recoverable = false;
            ++state_->recoveries;
            flush();
        }
        return !state_->lost;
    }

private:
    std::shared_ptr<ManualAudioStreamState> state_;
};

} // namespace

std::expected<std::unique_ptr<AudioStream>, AudioOutputError>
ManualAudioOutput::open(const AudioStreamConfig& config) {
    if (open_error_) {
        return std::unexpected(*open_error_);
    }
    if (!valid_audio_format(config.format) || !(config.buffer_seconds > 0.0)) {
        return std::unexpected(AudioOutputError::UnsupportedFormat);
    }
    auto state = std::make_shared<ManualAudioStreamState>();
    state->config = config;
    state->lost = absent_;
    streams_.push_back(state);
    return std::make_unique<ManualAudioStream>(std::move(state));
}

void ManualAudioOutput::advance(double seconds) {
    if (!(seconds > 0.0) || !std::isfinite(seconds)) {
        return;
    }
    for (const std::shared_ptr<ManualAudioStreamState>& stream : streams_) {
        if (!stream->running || stream->lost || stream->closed) {
            continue;
        }
        const double wanted =
            seconds * static_cast<double>(stream->config.format.sample_rate) + stream->carry_frames;
        // The epsilon keeps 0.1 s at 48 kHz at 4800 frames instead of 4799.
        const auto frames = static_cast<std::uint64_t>(std::floor(wanted + 1e-6));
        stream->carry_frames = std::max(0.0, wanted - static_cast<double>(frames));
        const std::uint64_t queued = stream->written_frames - stream->played_frames;
        if (frames > queued) {
            ++stream->underruns;
            stream->carry_frames = 0.0;
        }
        stream->played_frames += std::min(frames, queued);
    }
}

void ManualAudioOutput::lose_device() {
    absent_ = true;
    for (const std::shared_ptr<ManualAudioStreamState>& stream : streams_) {
        if (!stream->closed) {
            stream->lost = true;
            stream->recoverable = false;
        }
    }
}

void ManualAudioOutput::restore_device() {
    absent_ = false;
    for (const std::shared_ptr<ManualAudioStreamState>& stream : streams_) {
        stream->recoverable = stream->lost && !stream->closed;
    }
}

} // namespace tessera::hal

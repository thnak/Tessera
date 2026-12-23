// SPDX-License-Identifier: MIT

#include "../../worker_set.hpp"
#include "tessera/hal/platform_audio_output.hpp"
#include "wasapi_stream.hpp"

#include <chrono>
#include <utility>

namespace tessera::hal {
namespace {

using platform::windows::WasapiStreamState;

[[nodiscard]] double steady_seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

class WasapiAudioStream final : public AudioStream {
public:
    explicit WasapiAudioStream(std::shared_ptr<WasapiStreamState> state)
        : state_(std::move(state)) {}
    ~WasapiAudioStream() override {
        // The device thread ends on its own; the output that started it joins it later.
        state_->queue.close();
        state_->wake();
    }

    [[nodiscard]] AudioFormat format() const override {
        return state_->queue.format();
    }
    [[nodiscard]] std::size_t write(std::span<const float> interleaved) override {
        const std::size_t frames = state_->queue.write(interleaved);
        if (frames > 0 && state_->dry.load(std::memory_order_seq_cst)) {
            state_->wake();
        }
        return frames;
    }
    [[nodiscard]] std::size_t writable_frames() const override {
        return state_->queue.writable_frames();
    }
    void start() override {
        state_->queue.start();
        state_->wake();
    }
    void stop() override {
        state_->queue.stop(steady_seconds());
        state_->wake();
    }
    void flush() override {
        state_->queue.flush();
        state_->wake();
    }
    void set_gain(float gain) override {
        state_->queue.set_gain(gain);
    }
    [[nodiscard]] AudioClock clock() const override {
        return state_->queue.clock(steady_seconds());
    }
    [[nodiscard]] bool lost() const override {
        return state_->queue.lost();
    }
    [[nodiscard]] bool recover() override {
        if (!state_->queue.recover()) {
            return false;
        }
        state_->wake();
        return true;
    }

private:
    std::shared_ptr<WasapiStreamState> state_;
};

class WasapiAudioOutput final : public AudioOutput {
public:
    [[nodiscard]] std::expected<std::unique_ptr<AudioStream>, AudioOutputError>
    open(const AudioStreamConfig& config) override {
        if (!valid_audio_format(config.format) || !(config.buffer_seconds > 0.0)) {
            return std::unexpected(AudioOutputError::UnsupportedFormat);
        }
        auto state = std::make_shared<WasapiStreamState>(config);
        if (!state->command) {
            return std::unexpected(AudioOutputError::Backend);
        }
        workers_.run([state] { platform::windows::run_wasapi_stream(state); });
        return std::make_unique<WasapiAudioStream>(std::move(state));
    }

private:
    platform::windows::WorkerSet workers_;
};

} // namespace

std::unique_ptr<AudioOutput> create_audio_output() {
    return std::make_unique<WasapiAudioOutput>();
}

} // namespace tessera::hal

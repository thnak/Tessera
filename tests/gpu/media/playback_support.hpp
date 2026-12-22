// SPDX-License-Identifier: MIT
//
// What the Media Foundation playback tests share (issue #1303): a consumer that opens a lent
// picture the way a renderer does and reads its pixels, an audio device that records, and a session
// driven without a player.

#pragma once

#include "decode_device.hpp"
#include "tessera/hal/audio_output.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/media/platform_media.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <vector>

namespace tessera::testing::media {

using namespace tessera::ui::media;

inline int failures = 0;

inline bool expect(bool condition, std::string_view what) {
    if (!condition) {
        tessera::testing::err() << "FAIL: media_foundation: " << what << "\n";
        ++failures;
    }
    return condition;
}

inline double now_seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

// Real decode threads run behind these tests, so they wait for a state instead of a time.
inline bool wait_until(const std::function<bool()>& reached, double seconds = 10.0) {
    const double deadline = now_seconds() + seconds;
    while (!reached()) {
        if (now_seconds() > deadline) {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return true;
}

// The capabilities of a renderer on an adapter that takes pictures in one form.
inline rendering::rhi::ExternalTextureCaps caps_on(std::uint64_t luid, bool split = false,
                                                   bool deep = false) {
    rendering::rhi::ExternalTextureCaps caps;
    caps.adapter_luid = luid;
    caps.nv12 = !split;
    caps.nv12_split = split;
    caps.p010 = deep && !split;
    caps.p010_split = deep && split;
    return caps;
}

struct Pixels {
    // Luma rows, then chroma rows; the upper 8 bits of a P010 picture.
    std::vector<std::uint8_t> bytes;
    std::vector<std::uint16_t> deep; // the same as 10-bit codes, of a P010 picture
    std::size_t pitch = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

// Opens shared pictures on a device of its own, as the renderer does.
class PictureReader {
public:
    // Null when the adapter gives no device.
    static std::unique_ptr<PictureReader> create(std::uint64_t luid);
    // Waits for the picture's fence, then reads it back.
    [[nodiscard]] std::optional<Pixels> read(const VideoFrame& frame);

private:
    std::shared_ptr<platform::windows::DecodeDevice> device_;
};

// The hardware adapters and the software one, as LUIDs, best first.
[[nodiscard]] std::vector<std::uint64_t> adapter_luids();

// A device that never plays: it records what it gets and its clock is moved by the test.
struct Recording {
    std::mutex mutex;
    hal::AudioFormat format;
    std::vector<float> samples;
};
class RecordingStream final : public hal::AudioStream {
public:
    explicit RecordingStream(std::shared_ptr<Recording> recording)
        : recording_(std::move(recording)) {}
    [[nodiscard]] hal::AudioFormat format() const override {
        return recording_->format;
    }
    [[nodiscard]] std::size_t write(std::span<const float> interleaved) override {
        const std::lock_guard lock(recording_->mutex);
        recording_->samples.insert(recording_->samples.end(), interleaved.begin(),
                                   interleaved.end());
        return interleaved.size() / recording_->format.channels;
    }
    [[nodiscard]] std::size_t writable_frames() const override {
        return 4096;
    }
    void start() override {}
    void stop() override {}
    void flush() override {
        const std::lock_guard lock(recording_->mutex);
        recording_->samples.clear();
    }
    void set_gain(float) override {}
    [[nodiscard]] hal::AudioClock clock() const override {
        return {};
    }
    [[nodiscard]] bool lost() const override {
        return false;
    }

private:
    std::shared_ptr<Recording> recording_;
};
class RecordingOutput final : public hal::AudioOutput {
public:
    std::shared_ptr<Recording> recording = std::make_shared<Recording>();
    [[nodiscard]] std::expected<std::unique_ptr<hal::AudioStream>, hal::AudioOutputError>
    open(const hal::AudioStreamConfig& config) override {
        recording->format = config.format;
        return std::make_unique<RecordingStream>(recording);
    }
};

// One source opened on a provider, with the test in the player's place.
class Session {
public:
    Session(MediaProvider& provider, const std::string& src, PreloadMode mode,
            bool with_video = true);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Waits for the open; false with `error` set when it failed.
    bool opened();
    void open_audio();
    void seek(double position);
    // The next picture, or null at the end of the stream or after `seconds`.
    std::optional<VideoFrame> next(double seconds = 10.0);
    void give_back(const VideoFrame& frame, std::uint64_t fence_value = 0);

    MediaProvider& provider;
    MediaHandle handle = 0;
    MediaOutputs outputs;
    MediaOpenOutcome outcome;
    std::optional<MediaError> error;
    RecordingOutput audio;
    MediaEpoch epoch = 0;
};

} // namespace tessera::testing::media

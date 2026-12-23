// SPDX-License-Identifier: MIT
//
// One GStreamer pipeline of a session: `filesrc` or `appsrc` into `decodebin`, and one `appsink`
// per stream for the first video and the first audio track. A metadata pipeline stops in front of
// the decoders. Driven by the decode thread; GStreamer's threads only leave events here and poke
// the session.

#pragma once

#include "gst_api.hpp"
#include "gst_network.hpp"
#include "gst_session.hpp"
#include "tessera/hal/audio_output.hpp"

#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace tessera::platform::gstreamer {

struct PipelineConfig {
    std::string path;               // a local file; unused with `network`
    NetworkFeed* network = nullptr; // outlives the pipeline
    bool decode = false;
    bool wants_video = false; // a decoding pipeline only
    // The format announced to the player, which a later pipeline must keep.
    std::optional<hal::AudioFormat> audio;
};

struct PictureFormat {
    int width = 0;
    int height = 0;
    double frame_duration = 0.0; // 0 when the stream names no rate
};

class Pipeline {
public:
    // Returns a pipeline that is prerolling; `prerolled` or `error` follows with a poke.
    [[nodiscard]] static std::expected<std::unique_ptr<Pipeline>, ui::media::MediaError>
    open(const GstApi& api, Session& session, PipelineConfig config);
    ~Pipeline();
    Pipeline(const Pipeline&) = delete;
    Pipeline& operator=(const Pipeline&) = delete;

    [[nodiscard]] bool decodes() const noexcept {
        return config_.decode;
    }
    [[nodiscard]] bool prerolled() const;
    [[nodiscard]] std::optional<ui::media::MediaError> error() const;

    // --- once prerolled ------------------------------------------------------------------------
    // Empty without that stream.
    [[nodiscard]] std::optional<PictureFormat> picture_format() const;
    [[nodiscard]] std::optional<hal::AudioFormat> audio_format() const;
    [[nodiscard]] double duration() const; // seconds, 0 when unknown
    void play();
    [[nodiscard]] bool seek(double position);

    // Null without that stream (or in a metadata pipeline).
    [[nodiscard]] GstAppSink* video_sink() const;
    [[nodiscard]] GstAppSink* audio_sink() const;

private:
    enum class Kind : std::uint8_t { Video, Audio };

    Pipeline(const GstApi& api, Session& session, PipelineConfig config)
        : api_(api),
          session_(session),
          config_(std::move(config)) {}

    // gst_pipeline_build.cpp
    [[nodiscard]] bool build();
    [[nodiscard]] GstElement* add(const char* factory);
    void pad_added(GstPad* pad);
    [[nodiscard]] GstElement* decoded_branch(Kind kind);
    [[nodiscard]] int autoplug(GstElementFactory* factory) const;
    // gst_pipeline.cpp
    void on_message(GstMessage* message);
    [[nodiscard]] GstCaps* caps_of(GstElement* sink) const;

    const GstApi& api_;
    Session& session_;
    const PipelineConfig config_;
    GstElement* pipeline_ = nullptr;
    GstElement* decodebin_ = nullptr;

    mutable std::mutex mutex_;
    // The sink of each stream: an `appsink`, or a `fakesink` in a metadata pipeline.
    GstElement* video_ = nullptr;
    GstElement* audio_ = nullptr;
    bool prerolled_ = false;
    int orientation_turns_ = 0; // quarter turns named by the stream's tags
    std::optional<ui::media::MediaError> error_;
};

} // namespace tessera::platform::gstreamer

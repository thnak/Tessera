// SPDX-License-Identifier: MIT
//
// The decode thread of one session (issue #1303). It keeps the player's picture queue and audio
// buffer full and sleeps when they are; a paused, ended or hidden player takes nothing, so
// GStreamer's threads block on their full sinks and nothing runs.

#pragma once

#include "gst_pipeline.hpp"
#include "gst_session.hpp"

#include <cstdint>
#include <memory>
#include <optional>

namespace tessera::platform::gstreamer {

class DecodeLoop {
public:
    DecodeLoop(const GstApi& api, Session& session)
        : api_(api),
          session_(session) {}

    // Until the session is closed or has failed.
    void run();

private:
    // A sample pulled from a sink, mapped for reading.
    struct Sample;
    // One of the two streams of the current epoch.
    struct Track {
        bool ended = false;
        double from = 0.0; // samples that end before this are not wanted
    };

    // Opening (gst_decode_loop_open.cpp).
    [[nodiscard]] std::expected<void, ui::media::MediaError> open_pipeline(bool decode);
    void close_pipeline();
    void announce();
    void fail(ui::media::MediaError error);

    void begin_epoch(const Session::Seek& seek);
    void reposition();
    // One round; false when there is nothing to do but wait.
    [[nodiscard]] bool step();
    [[nodiscard]] bool deliver_picture();
    [[nodiscard]] bool read_picture();
    [[nodiscard]] bool deliver_audio();
    [[nodiscard]] bool read_audio();
    [[nodiscard]] bool report_ends();
    [[nodiscard]] std::optional<std::chrono::milliseconds> patience() const;

    const GstApi& api_;
    Session& session_;
    ui::media::MediaOutputs outputs_;
    std::unique_ptr<NetworkFeed> network_; // outlives the pipeline
    std::unique_ptr<Pipeline> pipeline_;
    ui::media::MediaInfo info_;

    std::optional<ui::media::VideoFrame> picture_; // pulled, not taken by the queue yet
    std::shared_ptr<const Sample> audio_;          // the block being written
    std::size_t audio_next_frame_ = 0;

    Track video_track_;
    Track audio_track_;
    double frame_duration_ = 0.0;
    ui::media::MediaEpoch epoch_ = 0;
    std::uint64_t pictures_ = 0;
    bool picture_shown_ = false; // the epoch has delivered one
    bool priming_ = true;        // the pictures of a new epoch are not queued yet
    bool reposition_ = false;    // the pipeline is not at the epoch's position yet
    bool playing_ = false;
    bool announced_ = false;
};

} // namespace tessera::platform::gstreamer

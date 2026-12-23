// SPDX-License-Identifier: MIT
//
// Opening half of `DecodeLoop`: the pipeline over a file or the network, and what the player is
// told about the source.

#include "gst_decode_loop.hpp"

#include <utility>

namespace tessera::platform::gstreamer {

std::expected<void, ui::media::MediaError> DecodeLoop::open_pipeline(bool decode) {
    close_pipeline();
    PipelineConfig config;
    config.decode = decode;
    config.wants_video = outputs_.video != nullptr && (!announced_ || info_.width > 0);
    config.audio = announced_ ? info_.audio : std::nullopt;
    if (const std::shared_ptr<ui::media::MediaByteSource>& bytes = session_.config().bytes) {
        if (network_ == nullptr) {
            auto opened = NetworkFeed::open(bytes);
            if (!opened) {
                return std::unexpected(std::move(opened.error()));
            }
            network_ = std::move(*opened);
        }
        config.network = network_.get();
    } else {
        config.path = session_.config().source.src;
    }
    auto opened = Pipeline::open(api_, session_, std::move(config));
    if (!opened) {
        return std::unexpected(std::move(opened.error()));
    }
    pipeline_ = std::move(*opened);
    reposition_ = video_track_.from > 0.0 || audio_track_.from > 0.0;
    return {};
}

void DecodeLoop::close_pipeline() {
    picture_.reset();
    audio_.reset();
    pipeline_.reset();
    playing_ = false;
}

void DecodeLoop::announce() {
    if (std::exchange(announced_, true)) {
        return;
    }
    ui::media::MediaOpenOutcome outcome;
    outcome.info = info_;
    outcome.metadata_fetched = true;
    outcome.decoder_created = pipeline_->decodes();
    outcome.first_frame_decoded = picture_shown_;
    outcome.media_segment_fetched = pipeline_->decodes();
    outcome.network_activity = session_.config().bytes != nullptr;
    session_.publish_open(std::move(outcome));
}

void DecodeLoop::fail(ui::media::MediaError error) {
    close_pipeline();
    // The player reads the one or the other, depending on how far the open came.
    if (announced_) {
        session_.fail(std::move(error));
    } else {
        session_.publish_open(std::unexpected(std::move(error)));
    }
}

} // namespace tessera::platform::gstreamer

// SPDX-License-Identifier: MIT

#include "gst_decode_loop.hpp"

#include <algorithm>
#include <cmath>
#include <span>
#include <utility>

namespace tessera::platform::gstreamer {
namespace {

using ui::media::AudioWriteResult;
using ui::media::VideoPushResult;

// Rounding of nanosecond timestamps.
constexpr double kTimeEpsilon = 1e-6;
// How far before the end a seek to the end lands when the stream names no frame rate.
constexpr double kEndMargin = 0.05;

} // namespace

// Keeps the sample, and so the buffer's memory, alive while the player draws it.
struct DecodeLoop::Sample final : ui::media::VideoPixels {
    Sample(const GstApi& gst, GstSample* taken)
        : api(gst),
          sample(taken) {
        buffer = api.gst_sample_get_buffer(sample);
        mapped = buffer != nullptr && api.gst_buffer_map(buffer, &map, GST_MAP_READ) != FALSE;
        if (mapped && GST_BUFFER_PTS_IS_VALID(buffer)) {
            const guint64 stream = api.gst_segment_to_stream_time(
                api.gst_sample_get_segment(sample), GST_FORMAT_TIME, GST_BUFFER_PTS(buffer));
            pts = GST_CLOCK_TIME_IS_VALID(stream) ? static_cast<double>(stream) / GST_SECOND : 0.0;
        }
        if (mapped && GST_BUFFER_DURATION_IS_VALID(buffer)) {
            duration = static_cast<double>(GST_BUFFER_DURATION(buffer)) / GST_SECOND;
        }
    }
    Sample(const Sample&) = delete;
    Sample& operator=(const Sample&) = delete;
    ~Sample() {
        if (mapped) {
            api.gst_buffer_unmap(buffer, &map);
        }
        api.gst_mini_object_unref(reinterpret_cast<GstMiniObject*>(sample));
    }

    const GstApi& api;
    GstSample* sample;
    GstBuffer* buffer = nullptr;
    GstMapInfo map{};
    bool mapped = false;
    double pts = 0.0;
    double duration = 0.0;
};

void DecodeLoop::run() {
    for (;;) {
        Session::Commands commands = session_.take_commands();
        if (commands.closed) {
            break;
        }
        const bool attached = commands.outputs.audio != nullptr;
        if (attached) {
            outputs_ = std::move(commands.outputs);
            if (commands.seek) {
                begin_epoch(*commands.seek);
            }
        }
        if (pipeline_ != nullptr && pipeline_->decodes() && !commands.decoding) {
            close_pipeline(); // `trim_prefetch`: nothing holds a decoder or the file
        }
        // A `preload="metadata"` open reads the header at once; a decoding one needs the outputs.
        const bool wanted = commands.decoding ? attached : !announced_;
        if (!wanted) {
            session_.wait(std::nullopt);
            continue;
        }
        if (pipeline_ == nullptr || pipeline_->decodes() != commands.decoding) {
            if (auto opened = open_pipeline(commands.decoding); !opened) {
                if (!session_.closed()) {
                    fail(std::move(opened.error()));
                }
                break;
            }
        }
        if (std::optional<ui::media::MediaError> error = pipeline_->error()) {
            if (!session_.closed()) {
                fail(std::move(*error));
            }
            break;
        }
        if (!pipeline_->prerolled()) {
            session_.wait(std::nullopt);
            continue;
        }
        if (!announced_) {
            info_.duration = pipeline_->duration();
            if (const std::optional<PictureFormat> picture = pipeline_->picture_format()) {
                info_.width = picture->width;
                info_.height = picture->height;
                frame_duration_ = picture->frame_duration;
            }
            info_.audio = pipeline_->audio_format();
        }
        if (!pipeline_->decodes()) {
            announce();
            close_pipeline();
            continue;
        }
        if (std::exchange(reposition_, false)) {
            reposition();
            continue; // it prerolls again
        }
        if (!std::exchange(playing_, true)) {
            pipeline_->play();
        }
        const bool progress = step();
        if (!announced_ &&
            (picture_shown_ || pipeline_->video_sink() == nullptr || video_track_.ended)) {
            announce();
        }
        if (!progress) {
            session_.wait(patience());
        }
    }
    close_pipeline();
}

void DecodeLoop::begin_epoch(const Session::Seek& seek) {
    epoch_ = seek.epoch;
    video_track_ = {false, seek.position};
    audio_track_ = {false, seek.position};
    picture_.reset();
    audio_.reset();
    picture_shown_ = false;
    priming_ = true;
    reposition_ = true;
    session_.publish_buffered(seek.position);
}

void DecodeLoop::reposition() {
    double target = std::min(video_track_.from, audio_track_.from);
    if (info_.duration > 0.0) {
        // A seek to the very end has no later picture: show the last one.
        const double margin = frame_duration_ > 0.0 ? frame_duration_ : kEndMargin;
        const double last = std::max(0.0, info_.duration - margin);
        target = std::min(target, last);
        video_track_.from = std::min(video_track_.from, last);
    }
    picture_.reset();
    audio_.reset();
    if (!pipeline_->seek(target)) {
        fail({ui::media::MediaErrorCode::DecodeFailed, "GStreamer could not seek"});
        session_.close();
    }
}

bool DecodeLoop::step() {
    bool progress = deliver_picture();
    progress = read_picture() || progress;
    // The sound starts the clock, so after a seek it waits until the picture queue is full:
    // decoding from a key frame far back takes a while, and every picture of that while would
    // be late.
    // `deliver_picture` ends it when the queue is full; a stream without pictures never starts it.
    priming_ = priming_ && pipeline_->video_sink() != nullptr && !video_track_.ended;
    progress = deliver_audio() || progress;
    progress = read_audio() || progress;
    return report_ends() || progress;
}

bool DecodeLoop::deliver_picture() {
    if (!picture_) {
        return false;
    }
    switch (outputs_.video->push(*picture_)) {
    case VideoPushResult::Queued:
        picture_shown_ = true;
        video_track_.from = std::max(video_track_.from, picture_->pts + picture_->duration);
        session_.publish_buffered(video_track_.from);
        picture_.reset();
        return true;
    case VideoPushResult::Full:
        priming_ = false;
        return false;
    case VideoPushResult::Stale:
    case VideoPushResult::Closed:
        break; // the seek or the close is on its way
    }
    return false;
}

bool DecodeLoop::read_picture() {
    GstAppSink* const sink = pipeline_->video_sink();
    if (sink == nullptr || outputs_.video == nullptr) {
        return false;
    }
    // Pictures from memory lend nothing: what came back only has to leave the list.
    while (outputs_.video->take_released()) {
    }
    if (picture_ || video_track_.ended) {
        return false;
    }
    GstSample* const taken = api_.gst_app_sink_try_pull_sample(sink, 0);
    if (taken == nullptr) {
        return false;
    }
    auto pixels = std::make_shared<Sample>(api_, taken);
    const std::optional<PictureFormat> format = pipeline_->picture_format();
    if (!pixels->mapped || !format || format->width <= 0 || format->height <= 0) {
        return true;
    }
    pixels->width = static_cast<std::uint32_t>(format->width);
    pixels->height = static_cast<std::uint32_t>(format->height);
    pixels->row_pitch = std::size_t{pixels->width} * 4; // RGBA in system memory is packed
    pixels->data = pixels->map.data;
    if (pixels->map.size < pixels->row_pitch * pixels->height) {
        return true;
    }
    const double duration = pixels->duration > 0.0 ? pixels->duration : format->frame_duration;
    if (pixels->pts + duration <= video_track_.from + kTimeEpsilon && duration > 0.0) {
        return true; // before the seek target
    }
    ui::media::VideoFrame frame;
    frame.pts = pixels->pts;
    frame.duration = duration;
    frame.epoch = epoch_;
    frame.pool = 1;
    frame.slot = static_cast<std::uint32_t>(pictures_++ % ui::media::VideoFrameQueue::kMaxSlots);
    frame.texture.extent = {pixels->width, pixels->height};
    frame.texture.format = rendering::rhi::ExternalTextureFormat::Rgba8Unorm;
    frame.pixels = std::move(pixels);
    picture_ = std::move(frame);
    return true;
}

bool DecodeLoop::deliver_audio() {
    if (!audio_ || !info_.audio || priming_ || outputs_.audio->discarding()) {
        return false;
    }
    const std::size_t channels = info_.audio->channels;
    const std::size_t frames = audio_->map.size / (channels * sizeof(float));
    const double rate = info_.audio->sample_rate;
    if (audio_next_frame_ >= frames) {
        audio_.reset();
        return true;
    }
    const std::span<const float> samples(reinterpret_cast<const float*>(audio_->map.data),
                                         frames * channels);
    const double pts = audio_->pts + static_cast<double>(audio_next_frame_) / rate;
    const AudioWriteResult written =
        outputs_.audio->write({pts, epoch_, samples.subspan(audio_next_frame_ * channels)});
    if (written.status != AudioWriteResult::Status::Ok || written.frames == 0) {
        return false;
    }
    audio_next_frame_ += written.frames;
    audio_track_.from =
        std::max(audio_track_.from, audio_->pts + static_cast<double>(audio_next_frame_) / rate);
    if (pipeline_->video_sink() == nullptr) {
        session_.publish_buffered(audio_track_.from);
    }
    return true;
}

bool DecodeLoop::read_audio() {
    GstAppSink* const sink = pipeline_->audio_sink();
    if (sink == nullptr) {
        return false;
    }
    // A stream whose header named no usable format was announced without sound; it is still
    // drained, or the demuxer stops.
    const bool discarding = !info_.audio || outputs_.audio->discarding();
    if (audio_ && !discarding) {
        return false;
    }
    GstSample* const taken = api_.gst_app_sink_try_pull_sample(sink, 0);
    if (taken == nullptr) {
        return false;
    }
    auto block = std::make_shared<Sample>(api_, taken);
    if (discarding || !block->mapped) {
        audio_.reset(); // nobody will hear it, but the demuxer must go on
        return true;
    }
    // The block may start before the seek target.
    const double early = std::max(0.0, (audio_track_.from - block->pts) * info_.audio->sample_rate);
    audio_next_frame_ = static_cast<std::size_t>(std::llround(early));
    audio_ = std::move(block);
    return true;
}

bool DecodeLoop::report_ends() {
    bool reported = false;
    GstAppSink* const video = pipeline_->video_sink();
    if (video != nullptr && outputs_.video != nullptr && !video_track_.ended && !picture_ &&
        api_.gst_app_sink_is_eos(video) != FALSE) {
        outputs_.video->end_of_stream(epoch_);
        video_track_.ended = reported = true;
    }
    GstAppSink* const audio = pipeline_->audio_sink();
    if (audio != nullptr && !audio_track_.ended && !audio_ &&
        api_.gst_app_sink_is_eos(audio) != FALSE) {
        outputs_.audio->end_of_stream(epoch_);
        audio_track_.ended = reported = true;
    }
    return reported;
}

std::optional<std::chrono::milliseconds> DecodeLoop::patience() const {
    // The device takes sound without telling, so look again before the buffer runs dry. A stopped
    // one takes nothing, and starting it notifies.
    if (audio_ && !priming_ && outputs_.audio->playing()) {
        return std::chrono::milliseconds(
            static_cast<std::int64_t>(ui::media::kAudioBufferSeconds * 500.0));
    }
    return std::nullopt;
}

} // namespace tessera::platform::gstreamer

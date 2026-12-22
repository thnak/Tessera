// SPDX-License-Identifier: MIT

#include "tessera/ui/media/media_audio.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::media {
namespace {

// A block that starts within this of where the previous one ended is contiguous: container
// timestamps are rounded (MP4 AAC to the timescale, Media Foundation to 100 ns).
constexpr double kContiguousSeconds = 0.005;

} // namespace

AudioWriteResult AudioTrack::write(const AudioBlock& block) {
    const std::lock_guard lock(mutex_);
    if (closed_) {
        return {AudioWriteResult::Status::Closed, 0};
    }
    if (block.epoch != epoch_) {
        return {AudioWriteResult::Status::Stale, 0};
    }
    const std::size_t offered = block.interleaved.size() / format_.channels;
    if (discarding_) {
        return {AudioWriteResult::Status::Ok, offered};
    }
    if (stream_ == nullptr || offered == 0) {
        return {AudioWriteResult::Status::Ok, 0};
    }
    const std::size_t taken =
        std::min(stream_->write(block.interleaved.first(offered * format_.channels)), offered);
    if (taken > 0) {
        add_anchor(block.pts);
        written_frames_ += taken;
    }
    return {AudioWriteResult::Status::Ok, taken};
}

void AudioTrack::add_anchor(double pts) {
    if (anchor_count_ > 0) {
        const Anchor& last = anchors_[anchor_count_ - 1];
        const double expected = last.pts + static_cast<double>(written_frames_ - last.frame) /
                                               static_cast<double>(format_.sample_rate);
        if (std::fabs(pts - expected) <= kContiguousSeconds) {
            return;
        }
    }
    if (anchor_count_ == kMaxAnchors) {
        std::move(anchors_.begin() + 1, anchors_.end(), anchors_.begin());
        --anchor_count_;
    }
    anchors_[anchor_count_++] = Anchor{written_frames_, pts};
}

std::size_t AudioTrack::writable_frames() const {
    const std::lock_guard lock(mutex_);
    return stream_ != nullptr && !closed_ ? stream_->writable_frames() : 0;
}

void AudioTrack::end_of_stream(MediaEpoch epoch) {
    const std::lock_guard lock(mutex_);
    if (epoch == epoch_) {
        end_of_stream_ = true;
    }
}

void AudioTrack::set_producer_notify(std::function<void()> notify) {
    const std::lock_guard lock(mutex_);
    producer_notify_ = std::move(notify);
}

void AudioTrack::notify_producer() const {
    std::function<void()> notify;
    {
        const std::lock_guard lock(mutex_);
        notify = producer_notify_;
    }
    if (notify) {
        notify();
    }
}

std::expected<void, hal::AudioOutputError> AudioTrack::open(hal::AudioOutput& output,
                                                            const hal::AudioFormat& format) {
    if (!hal::valid_audio_format(format)) {
        return std::unexpected(hal::AudioOutputError::UnsupportedFormat);
    }
    std::expected<std::unique_ptr<hal::AudioStream>, hal::AudioOutputError> stream =
        output.open(hal::AudioStreamConfig{format, kAudioBufferSeconds});
    if (!stream) {
        return std::unexpected(stream.error());
    }
    {
        const std::lock_guard lock(mutex_);
        stream_ = std::move(*stream);
        format_ = format;
        discarding_ = false;
        anchor_count_ = 0;
        written_frames_ = 0;
        stream_->set_gain(gain_);
        if (playing_) {
            stream_->start();
        }
    }
    notify_producer();
    return {};
}

void AudioTrack::discard_all(const hal::AudioFormat& format) {
    {
        const std::lock_guard lock(mutex_);
        stream_.reset();
        format_ = format;
        format_.channels = std::max<std::uint32_t>(1, format.channels);
        discarding_ = true;
        anchor_count_ = 0;
    }
    notify_producer();
}

void AudioTrack::set_playing(bool playing) {
    {
        const std::lock_guard lock(mutex_);
        if (playing == playing_) {
            return;
        }
        playing_ = playing;
        if (stream_ != nullptr) {
            playing ? stream_->start() : stream_->stop();
        }
    }
    if (playing) {
        notify_producer();
    }
}

bool AudioTrack::playing() const {
    const std::lock_guard lock(mutex_);
    return playing_;
}

bool AudioTrack::discarding() const {
    const std::lock_guard lock(mutex_);
    return discarding_;
}

void AudioTrack::set_gain(float gain) {
    const std::lock_guard lock(mutex_);
    gain_ = std::clamp(gain, 0.0f, 1.0f);
    if (stream_ != nullptr) {
        stream_->set_gain(gain_);
    }
}

void AudioTrack::begin_epoch(MediaEpoch epoch) {
    {
        const std::lock_guard lock(mutex_);
        epoch_ = epoch;
        end_of_stream_ = false;
        anchor_count_ = 0;
        written_frames_ = 0;
        if (stream_ != nullptr) {
            stream_->flush();
        }
    }
    notify_producer();
}

void AudioTrack::close() {
    {
        const std::lock_guard lock(mutex_);
        closed_ = true;
        stream_.reset();
    }
    notify_producer();
}

bool AudioTrack::take_lost() {
    {
        const std::lock_guard lock(mutex_);
        if (stream_ == nullptr || !stream_->lost()) {
            return false;
        }
        stream_.reset();
        discarding_ = true;
    }
    notify_producer();
    return true;
}

bool AudioTrack::opened() const {
    const std::lock_guard lock(mutex_);
    return stream_ != nullptr;
}

bool AudioTrack::masters_clock() const {
    const std::lock_guard lock(mutex_);
    if (stream_ == nullptr || closed_ || stream_->lost()) {
        return false;
    }
    return !(end_of_stream_ && stream_->clock().played_frames >= written_frames_);
}

std::optional<double> AudioTrack::position() const {
    const std::lock_guard lock(mutex_);
    if (stream_ == nullptr || anchor_count_ == 0) {
        return std::nullopt;
    }
    const std::uint64_t played = std::min(stream_->clock().played_frames, written_frames_);
    std::size_t index = anchor_count_ - 1;
    while (index > 0 && anchors_[index].frame > played) {
        --index;
    }
    const Anchor& anchor = anchors_[index];
    if (anchor.frame > played) {
        return anchor.pts;
    }
    return anchor.pts +
           static_cast<double>(played - anchor.frame) / static_cast<double>(format_.sample_rate);
}

bool AudioTrack::starved() const {
    const std::lock_guard lock(mutex_);
    return stream_ != nullptr && !end_of_stream_ &&
           stream_->clock().played_frames >= written_frames_;
}

void MediaClock::set_position(double position, double now) noexcept {
    position_ = position;
    last_now_ = now;
    waiting_since_.reset();
}

void MediaClock::start(double now) noexcept {
    running_ = true;
    last_now_ = now;
    waiting_since_.reset();
}

double MediaClock::advance(double now, const AudioTrack& audio) {
    const double elapsed = std::max(0.0, now - last_now_);
    last_now_ = now;
    if (!running_) {
        return position_;
    }
    if (!audio.masters_clock()) {
        waiting_since_.reset();
        position_ += elapsed;
        return position_;
    }
    if (const std::optional<double> heard = audio.position()) {
        position_ = std::max(position_, *heard);
    }
    if (!audio.starved()) {
        waiting_since_.reset();
    } else if (!waiting_since_) {
        waiting_since_ = now;
    }
    return position_;
}

} // namespace tessera::ui::media

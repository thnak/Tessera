// SPDX-License-Identifier: MIT

#include "tessera/ui/media/media_audio.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace tessera::ui::media {
namespace {

// A block that starts within this of where the previous one ended is contiguous: container
// timestamps are rounded (MP4 AAC to the timescale, Media Foundation to 100 ns).
constexpr double kContiguousSeconds = 0.005;
// A device clock that has come this far runs steadily; the first reports of a new one may not.
constexpr double kSettledSeconds = 0.02;
constexpr double kNever = -std::numeric_limits<double>::infinity();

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
    if (sound_ != Sound::Attached) {
        return {AudioWriteResult::Status::Ok, write_silent(block, offered)};
    }
    std::size_t late = 0;
    if (aligning_) {
        const std::optional<std::size_t> skipped = align(block, offered);
        if (!skipped || *skipped == offered) {
            return {AudioWriteResult::Status::Ok, skipped.value_or(0)};
        }
        late = *skipped;
    }
    const std::size_t left = offered - late;
    const std::size_t taken = std::min(
        stream_->write(block.interleaved.subspan(late * format_.channels, left * format_.channels)),
        left);
    if (taken > 0) {
        add_anchor(block.pts + static_cast<double>(late) / format_.sample_rate);
        written_frames_ += taken;
        aligning_ = false;
    }
    return {AudioWriteResult::Status::Ok, late + taken};
}

std::size_t AudioTrack::write_silent(const AudioBlock& block, std::size_t offered) const {
    const double frames = std::floor((silent_until_ - block.pts) * format_.sample_rate);
    return frames > 0.0 ? static_cast<std::size_t>(std::min(frames, static_cast<double>(offered)))
                        : 0;
}

std::optional<std::size_t> AudioTrack::align(const AudioBlock& block, std::size_t offered) {
    const Anchor& joined = anchors_[0];
    const double next = joined.pts + static_cast<double>(written_frames_ - joined.frame) /
                                         static_cast<double>(format_.sample_rate);
    const double early = std::round((block.pts - next) * format_.sample_rate);
    if (early <= 0.0) {
        return static_cast<std::size_t>(std::min(-early, static_cast<double>(offered)));
    }
    // A gap longer than the buffer is filled in as many calls as it takes.
    const auto gap =
        static_cast<std::size_t>(std::min(early, static_cast<double>(stream_->writable_frames())));
    if (write_silence(gap) == gap && static_cast<double>(gap) >= early) {
        return 0;
    }
    return std::nullopt;
}

std::size_t AudioTrack::write_silence(std::size_t frames) {
    static constexpr std::array<float, 2048> kSilence{};
    std::size_t written = 0;
    while (written < frames) {
        const std::size_t part = std::min(frames - written, kSilence.size() / format_.channels);
        const std::size_t taken =
            stream_->write(std::span<const float>(kSilence).first(part * format_.channels));
        written += taken;
        if (taken < part) {
            break;
        }
    }
    written_frames_ += written;
    return written;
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
        const bool join = stream_ != nullptr && sound_ != Sound::Attached;
        stream_ = std::move(*stream);
        format_ = format;
        discarding_ = false;
        sound_ = Sound::Attached;
        aligning_ = false;
        anchor_count_ = 0;
        written_frames_ = 0;
        stream_->set_gain(gain_);
        if (playing_) {
            stream_->start();
        }
        if (join) {
            start_joining();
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
        sound_ = Sound::Attached;
        aligning_ = false;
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
        aligning_ = false;
        silent_until_ = kNever; // until the next `follow` knows the position
        if (stream_ != nullptr) {
            stream_->flush();
            if (sound_ == Sound::Joining && !stream_->lost()) {
                sound_ = Sound::Attached; // an epoch starts with its sound, on any device
            }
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
        if (sound_ == Sound::Silent) {
            return false;
        }
        const bool news = sound_ == Sound::Attached;
        sound_ = Sound::Silent;
        aligning_ = false;
        silent_until_ = kNever;
        if (!news) {
            return false; // it was lost again before anything was heard
        }
    }
    notify_producer();
    return true;
}

void AudioTrack::start_joining() {
    sound_ = Sound::Joining;
    aligning_ = false;
    anchor_count_ = 0;
    written_frames_ = 0;
    // A device only counts while it has something to play.
    (void)write_silence(stream_->writable_frames());
}

void AudioTrack::follow(double position, double ahead) {
    {
        const std::lock_guard lock(mutex_);
        if (sound_ == Sound::Attached || stream_ == nullptr || !playing_) {
            return;
        }
        silent_until_ = position + ahead;
        if (sound_ == Sound::Silent) {
            if (!end_of_stream_ && stream_->recover()) {
                start_joining();
            }
            return;
        }
        const std::uint64_t played = stream_->clock().played_frames;
        const double heard = static_cast<double>(played) / format_.sample_rate;
        if (stream_->lost() || heard < kSettledSeconds) {
            (void)write_silence(stream_->writable_frames());
            return;
        }
        // Frame 0 of the silence was at this source time, so the device's position is `position`.
        anchors_[0] = Anchor{0, position - heard};
        anchor_count_ = 1;
        aligning_ = true;
        sound_ = Sound::Attached;
    }
    notify_producer();
}

bool AudioTrack::silent() const {
    const std::lock_guard lock(mutex_);
    return sound_ != Sound::Attached;
}

bool AudioTrack::joining() const {
    const std::lock_guard lock(mutex_);
    return sound_ == Sound::Joining;
}

bool AudioTrack::opened() const {
    const std::lock_guard lock(mutex_);
    return stream_ != nullptr;
}

bool AudioTrack::masters_clock() const {
    const std::lock_guard lock(mutex_);
    if (stream_ == nullptr || closed_ || sound_ != Sound::Attached || stream_->lost()) {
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
    return stream_ != nullptr && !end_of_stream_ && sound_ == Sound::Attached &&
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

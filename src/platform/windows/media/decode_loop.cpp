// SPDX-License-Identifier: MIT

#include "decode_loop.hpp"
#include "mf_byte_stream.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <utility>

namespace tessera::platform::windows {
namespace {

using ui::media::AudioWriteResult;
using ui::media::VideoPushResult;

// Rounding of 100 ns timestamps.
constexpr double kTimeEpsilon = 1e-6;
// After this many pictures a recovered device counts as healthy.
constexpr unsigned kHealthyPictures = 100;

[[nodiscard]] std::uint64_t next_pool_id() noexcept {
    static std::atomic<std::uint64_t> last{0};
    return ++last;
}

} // namespace

DecodeLoop::DecodeLoop(const MfApi& api, MfSession& session)
    : api_(api),
      session_(session) {}

DecodeLoop::~DecodeLoop() = default;

void DecodeLoop::run() {
    for (;;) {
        MfSession::Commands commands = session_.take_commands();
        if (commands.closed) {
            return;
        }
        if (reader_ == nullptr && !announced_ && !commands.decoding) {
            // `preload="metadata"`: the header only, no decoder.
            if (const HRESULT result = open_reader({}); FAILED(result)) {
                if (!recover(result)) {
                    return;
                }
                continue;
            }
        }
        if (commands.outputs.audio == nullptr) {
            session_.wait(std::nullopt); // the player attaches right after its open
            // The seek of an unattached session does not exist, so none is lost here.
            continue;
        }
        outputs_ = std::move(commands.outputs);
        if (commands.seek) {
            begin_epoch(*commands.seek);
        }
        if (decoding_ && device_ != nullptr && commands.target != target_) {
            stop_decoder(); // the window moved to another adapter
        }
        target_ = commands.target;
        if (!commands.decoding) {
            if (decoding_) {
                stop_decoder();
            }
            announce();
            reader_.reset(); // nothing holds the file while nobody plays it
            session_.wait(std::nullopt);
            continue;
        }
        bool progress = false;
        HRESULT result = decoding_ ? S_OK : start_decoder();
        if (SUCCEEDED(result)) {
            result = step(progress);
        }
        if (FAILED(result)) {
            if (!recover(result)) {
                return;
            }
            continue;
        }
        if (!announced_ && (picture_shown_ || !video_track_.active || video_track_.ended)) {
            announce();
        }
        if (!progress) {
            session_.wait(patience());
        }
    }
}

void DecodeLoop::begin_epoch(const MfSession::Seek& seek) {
    epoch_ = seek.epoch;
    video_track_.from = seek.position;
    audio_track_.from = seek.position;
    if (picture_) {
        // Never pushed, so the slot is still this thread's.
        pictures_->take_back({picture_->pool, picture_->slot, picture_->ready_value});
        picture_.reset();
    }
    audio_ = {};
    skipped_.Reset();
    picture_shown_ = false;
    priming_ = true;
    for (Track* const track : {&video_track_, &audio_track_}) {
        track->ended = !track->active;
        track->reported = false;
    }
    reposition_ = true;
    session_.publish_buffered(seek.position);
}

HRESULT DecodeLoop::step(bool& progress) {
    if (std::exchange(reposition_, false)) {
        if (const HRESULT result = reader_->seek(std::min(video_track_.from, audio_track_.from));
            FAILED(result)) {
            return result;
        }
    }
    take_back_pictures();
    progress = deliver_picture();
    progress = deliver_audio() || progress;
    const bool wants_sound = audio_track_.active && !audio_track_.ended &&
                             !outputs_.audio->discarding() && audio_.empty(info_.audio->channels);
    const bool wants_picture = video_track_.active && !video_track_.ended && !picture_ &&
                               (pictures_ == nullptr || pictures_->has_room());
    // The sound starts the clock, so after a seek it waits until the picture queue is full:
    // decoding from a key frame far back or asking a server takes a while, and every picture of
    // that while would be late. From then on the sound comes first: a gap in it is heard, a late
    // picture is only dropped.
    priming_ = priming_ && wants_picture;
    if (wants_picture && (priming_ || !wants_sound)) {
        progress = true;
        return read_picture();
    }
    if (wants_sound) {
        progress = true;
        return read_audio();
    }
    progress = report_ends() || progress;
    return S_OK;
}

void DecodeLoop::take_back_pictures() {
    if (outputs_.video == nullptr) {
        return;
    }
    while (const std::optional<ui::media::ReleasedFrame> frame = outputs_.video->take_released()) {
        if (pictures_ != nullptr) {
            pictures_->take_back(*frame);
        }
        for (const std::unique_ptr<SharedPictures>& pool : retired_) {
            pool->take_back(*frame);
        }
    }
    std::erase_if(retired_,
                  [](const std::unique_ptr<SharedPictures>& pool) { return pool->all_returned(); });
}

bool DecodeLoop::deliver_picture() {
    if (!picture_) {
        return false;
    }
    switch (outputs_.video->push(*picture_)) {
    case VideoPushResult::Queued:
        picture_shown_ = true;
        video_track_.from = std::max(video_track_.from, picture_->pts + picture_->duration);
        if (++pictures_since_recovery_ > kHealthyPictures) {
            recoveries_ = 0;
        }
        session_.publish_buffered(std::max(video_track_.from, audio_track_.from));
        picture_.reset();
        return true;
    case VideoPushResult::Full:
        return false;
    case VideoPushResult::Stale:
    case VideoPushResult::Closed:
        break; // the seek or the close is on its way; `begin_epoch` takes the slot back
    }
    return false;
}

bool DecodeLoop::deliver_audio() {
    if (!info_.audio || audio_.empty(info_.audio->channels)) {
        return false;
    }
    const std::size_t channels = info_.audio->channels;
    const AudioWriteResult written = outputs_.audio->write(
        {audio_.pts, epoch_,
         std::span<const float>(audio_.samples).subspan(audio_.next_frame * channels)});
    if (written.status != AudioWriteResult::Status::Ok || written.frames == 0) {
        return false;
    }
    audio_.next_frame += written.frames;
    audio_.pts +=
        static_cast<double>(written.frames) / static_cast<double>(info_.audio->sample_rate);
    audio_track_.from = std::max(audio_track_.from, audio_.pts);
    if (!video_track_.active) {
        session_.publish_buffered(audio_track_.from);
    }
    return true;
}

bool DecodeLoop::report_ends() {
    bool reported = false;
    if (video_track_.ended && !video_track_.reported && !picture_ && outputs_.video != nullptr) {
        outputs_.video->end_of_stream(epoch_);
        video_track_.reported = reported = true;
    }
    if (audio_track_.ended && !audio_track_.reported &&
        (!info_.audio || audio_.empty(info_.audio->channels))) {
        outputs_.audio->end_of_stream(epoch_);
        audio_track_.reported = reported = true;
    }
    return reported;
}

HRESULT DecodeLoop::read_picture() {
    MfSampleRead read;
    if (const HRESULT result = reader_->read(MfStream::Video, read); FAILED(result)) {
        return result;
    }
    if (read.type_changed) {
        retire_pictures();
    }
    if (read.sample != nullptr) {
        if (read.pts + read.duration > video_track_.from + kTimeEpsilon) {
            return store_picture(*read.sample.Get(), read.pts, read.duration);
        }
        skipped_ = read.sample;
        skipped_pts_ = read.pts;
    }
    if (read.ended) {
        video_track_.ended = true;
        if (skipped_ != nullptr && !picture_shown_ && !picture_) {
            // A seek to the end: there is no later picture, so the last one is the one to show.
            const Microsoft::WRL::ComPtr<IMFSample> last = std::move(skipped_);
            return store_picture(*last.Get(), skipped_pts_, 0.0);
        }
    }
    return S_OK;
}

HRESULT DecodeLoop::store_picture(IMFSample& sample, double pts, double duration) {
    skipped_.Reset();
    ui::media::VideoFrame frame;
    HRESULT result = S_OK;
    // Twice, because a pool the renderer never gives back is replaced by a new one.
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (pictures_ == nullptr) {
            PictureLayout layout;
            if (result = reader_->picture_layout(layout); FAILED(result)) {
                return result;
            }
            pictures_ =
                std::make_unique<SharedPictures>(device_, next_pool_id(), layout, target_.split);
        }
        result = pictures_->write(sample, frame);
        if (result != HRESULT_FROM_WIN32(ERROR_TIMEOUT)) {
            break;
        }
        retire_pictures();
    }
    if (SUCCEEDED(result)) {
        frame.pts = pts;
        frame.duration = duration;
        frame.epoch = epoch_;
        picture_ = frame;
    }
    return result;
}

HRESULT DecodeLoop::read_audio() {
    MfSampleRead read;
    if (const HRESULT result = reader_->read(MfStream::Audio, read); FAILED(result)) {
        return result;
    }
    audio_track_.ended = read.ended;
    if (read.sample == nullptr) {
        return S_OK;
    }
    Microsoft::WRL::ComPtr<IMFMediaBuffer> buffer;
    BYTE* data = nullptr;
    DWORD bytes = 0;
    HRESULT result = read.sample->ConvertToContiguousBuffer(&buffer);
    if (SUCCEEDED(result)) {
        result = buffer->Lock(&data, nullptr, &bytes);
    }
    if (FAILED(result)) {
        return result;
    }
    const std::size_t channels = info_.audio->channels;
    const double rate = info_.audio->sample_rate;
    const std::size_t frames = bytes / (channels * sizeof(float));
    audio_.samples.resize(frames * channels);
    std::memcpy(audio_.samples.data(), data, audio_.samples.size() * sizeof(float));
    (void)buffer->Unlock();
    // The block may start before the seek target.
    const double early = std::max(0.0, (audio_track_.from - read.pts) * rate);
    audio_.next_frame = early >= static_cast<double>(frames)
                            ? frames
                            : static_cast<std::size_t>(std::llround(early));
    audio_.pts = read.pts + static_cast<double>(audio_.next_frame) / rate;
    return S_OK;
}

void DecodeLoop::retire_pictures() {
    if (pictures_ != nullptr) {
        retired_.push_back(std::move(pictures_));
    }
}

std::optional<std::chrono::milliseconds> DecodeLoop::patience() const {
    // The device takes sound without telling, so look again before the buffer runs dry. A stopped
    // one takes nothing, and starting it notifies.
    if (info_.audio && !audio_.empty(info_.audio->channels) && outputs_.audio->playing()) {
        return std::chrono::milliseconds(
            static_cast<std::int64_t>(ui::media::kAudioBufferSeconds * 500.0));
    }
    return std::nullopt;
}

} // namespace tessera::platform::windows

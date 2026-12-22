// SPDX-License-Identifier: MIT
//
// Output half of `MediaPlayer` (issue #1303): the frame queue, the audio track and the clock they
// share, the picture for the current position, and when the player next needs a tick.

#include "tessera/diagnostics/log.hpp"
#include "tessera/ui/media/media_player.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

namespace tessera::ui::media {
namespace {

// While the clock waits for sound the next block may arrive without a wake, so look again soon.
constexpr double kAudioWaitPollSeconds = 0.05;
// A change of the default device takes a moment and is not worth a word.
constexpr double kAudioLossReportSeconds = 1.0;

} // namespace

void MediaPlayer::create_outputs() {
    outputs_.audio = std::make_shared<AudioTrack>();
    outputs_.audio->begin_epoch(epoch_);
    outputs_.audio->set_gain(state_.muted ? 0.0f : static_cast<float>(state_.volume));
    if (kind_ == MediaElementKind::Video) {
        outputs_.video = std::make_shared<VideoFrameQueue>();
        outputs_.video->begin_epoch(epoch_);
        outputs_.video->set_consumer_notify(config_.wake);
    }
    provider_->attach_outputs(handle_, outputs_);
}

void MediaPlayer::close_outputs() {
    if (outputs_.video != nullptr) {
        if (scheduler_.current() != nullptr) {
            ++frame_serial_;
        }
        scheduler_.clear(*outputs_.video);
        outputs_.video->close();
    }
    if (outputs_.audio != nullptr) {
        outputs_.audio->close();
    }
    outputs_ = {};
    audio_silent_ = false;
    audio_lost_since_.reset();
    media_clock_.stop();
    epoch_ = 0;
}

void MediaPlayer::start_audio() {
    if (!info_.audio || outputs_.audio == nullptr) {
        return;
    }
    // Playing again is a moment to try a new stream, whatever happened to the old one.
    const bool replace = outputs_.audio->silent() && !outputs_.audio->joining();
    if (outputs_.audio->opened() && !replace) {
        return;
    }
    if (config_.audio_output == nullptr) {
        outputs_.audio->discard_all(*info_.audio);
        return;
    }
    if (const std::expected<void, hal::AudioOutputError> opened =
            outputs_.audio->open(*config_.audio_output, *info_.audio);
        !opened && !replace) {
        // The picture still plays, on the pacer clock.
        outputs_.audio->discard_all(*info_.audio);
        audio_silent_ = true;
        log_once(audio_logged_, "TESSERA_MEDIA_AUDIO_OUTPUT_UNAVAILABLE",
                 "no audio stream could be opened; playing without sound");
    }
}

std::expected<void, MediaError> MediaPlayer::restore_audio(double now) {
    const bool was_silent = std::exchange(audio_silent_, false);
    start_audio();
    if (!was_silent || audio_silent_) {
        return {};
    }
    begin_epoch(state_.position, now);
    return provider_->seek(handle_, state_.position, epoch_);
}

void MediaPlayer::sync_running() {
    const bool run = state_.playing && !suspended();
    if (run && !media_clock_.running()) {
        media_clock_.start(now_seconds());
    } else if (!run) {
        media_clock_.stop();
    }
    if (outputs_.audio != nullptr) {
        outputs_.audio->set_playing(run);
    }
}

void MediaPlayer::begin_epoch(double position, double now) {
    ++epoch_;
    if (outputs_.video != nullptr) {
        outputs_.video->begin_epoch(epoch_);
        scheduler_.begin_epoch();
    }
    if (outputs_.audio != nullptr) {
        outputs_.audio->begin_epoch(epoch_);
    }
    media_clock_.set_position(position, now);
    state_.position = position;
}

void MediaPlayer::advance_position(double now, double live_edge) {
    if (outputs_.audio->take_lost()) {
        audio_lost_since_ = now;
    }
    const double position = media_clock_.advance(now, *outputs_.audio);
    follow_audio(position, now);
    if (!state_.playing) {
        return;
    }
    state_.position = position;
    if (state_.is_live) {
        state_.position = std::min(position, live_edge);
    } else if (state_.duration > 0.0 && position >= state_.duration) {
        finish_or_loop(now);
    }
}

void MediaPlayer::follow_audio(double position, double now) {
    if (!audio_lost_since_) {
        return;
    }
    // Without pictures the next tick may be as far away as the next `onTimeUpdate`.
    const double tick = outputs_.video != nullptr ? 0.0 : config_.time_update_interval_seconds;
    outputs_.audio->follow(position, kAudioBufferSeconds + tick);
    if (!outputs_.audio->silent()) {
        audio_lost_since_.reset();
    } else if (now - *audio_lost_since_ >= kAudioLossReportSeconds) {
        log_once(audio_logged_, "TESSERA_MEDIA_AUDIO_DEVICE_LOST",
                 "there is no audio device; playing without sound until there is one");
    }
}

void MediaPlayer::finish_or_loop(double now) {
    if (loop_) {
        const double start = std::max(0.0, std::fmod(state_.position, state_.duration));
        begin_epoch(start, now);
        if (const std::expected<void, MediaError> moved = provider_->seek(handle_, start, epoch_);
            !moved) {
            fail_session(moved.error());
        }
        return;
    }
    state_.position = state_.duration;
    state_.playing = false;
    state_.ended = true;
    state_.buffering = false;
    sync_running();
    media_clock_.set_position(state_.position, now);
    MediaEvent playing;
    playing.kind = MediaEventKind::PlayingChange;
    emit(std::move(playing));
    if (!ended_emitted_) {
        ended_emitted_ = true;
        MediaEvent ended;
        ended.kind = MediaEventKind::Ended;
        emit(std::move(ended));
    }
}

void MediaPlayer::update_picture() {
    if (outputs_.video != nullptr && !suspended() &&
        scheduler_.update(*outputs_.video, state_.position)) {
        ++frame_serial_;
    }
}

void MediaPlayer::fail_session(MediaError error) {
    const bool was_playing = std::exchange(state_.playing, false);
    state_.buffering = false;
    state_.stalled = false;
    close_source();
    if (was_playing) {
        MediaEvent event;
        event.kind = MediaEventKind::PlayingChange;
        emit(std::move(event));
    }
    report_error(std::move(error));
}

double MediaPlayer::next_wake() const {
    if (!mounted_ || handle_ == 0 || !state_.playing || suspended()) {
        return std::numeric_limits<double>::infinity();
    }
    const double now = last_tick_at_;
    if (media_clock_.waiting()) {
        return now + kAudioWaitPollSeconds;
    }
    double wake = std::max(now, last_time_update_at_ + config_.time_update_interval_seconds);
    if (outputs_.audio != nullptr && outputs_.audio->joining()) {
        wake = std::min(wake, now + kAudioWaitPollSeconds); // a few times, until the device runs
    }
    if (!state_.is_live && state_.duration > state_.position) {
        wake = std::min(wake, now + state_.duration - state_.position);
    }
    if (outputs_.video != nullptr) {
        // An empty queue wakes the player itself when the next frame arrives.
        if (const std::optional<double> pts = outputs_.video->front_pts()) {
            wake = std::min(wake, now + std::max(0.0, *pts - state_.position));
        }
    }
    return wake;
}

void MediaPlayer::set_start_position(double position) {
    if (std::isfinite(position) && position >= 0.0) {
        start_position_ = position;
    }
}

void MediaPlayer::start_when_ready() {
    if (state_.playing) {
        return;
    }
    autostart_ = true;
    if (!mounted_ || opening_) {
        return;
    }
    if (handle_ == 0) {
        reset_for_open();
        autostart_ = true;
        if (!open_source_sequence(PreloadMode::Auto, /*for_play=*/true) || opening_) {
            return;
        }
    }
    run_when_ready();
}

void MediaPlayer::log_once(bool& logged, std::string_view code, std::string_view detail) {
    if (std::exchange(logged, true) || logger_ == nullptr) {
        return;
    }
    std::string message(code);
    message += ": player=";
    message += config_.id;
    message += ' ';
    message += detail;
    (void)logger_->log(diagnostics::LogLevel::Warn, diagnostics::LogCategory::Audio,
                       std::move(message));
}

} // namespace tessera::ui::media

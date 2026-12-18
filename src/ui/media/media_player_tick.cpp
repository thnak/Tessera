// SPDX-License-Identifier: MIT

#include "tessera/ui/media/media_player.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::media {
namespace {

MediaEvent time_update_event(const MediaPlayerState& state, double buffered, double seekable_start,
                             double seekable_end) {
    MediaEvent event;
    event.kind = MediaEventKind::TimeUpdate;
    event.position = state.position;
    event.duration = state.duration;
    event.buffered = buffered;
    event.seekable_start = seekable_start;
    event.seekable_end = seekable_end;
    event.live_latency = state.live_latency;
    return event;
}

MediaEvent progress_event(double buffered) {
    MediaEvent event;
    event.kind = MediaEventKind::Progress;
    event.buffered = buffered;
    return event;
}

} // namespace

void MediaPlayer::emit_time_update(double now) {
    if (!state_.playing || !state_.ready) {
        return;
    }
    if (now - last_time_update_at_ < config_.time_update_interval_seconds) {
        return;
    }
    last_time_update_at_ = now;
    emit(time_update_event(state_, state_.buffered, state_.is_live ? state_.seekable_start : 0.0,
                           state_.is_live ? state_.seekable_end : state_.duration));
}

void MediaPlayer::emit_progress(double now) {
    if (!state_.ready) {
        return;
    }
    if (std::fabs(state_.buffered - last_event_buffered_) <= 1e-9) {
        return;
    }
    if (now - last_progress_event_at_ < config_.progress_interval_seconds) {
        return;
    }
    last_progress_event_at_ = now;
    last_event_buffered_ = state_.buffered;
    emit(progress_event(state_.buffered));
}

void MediaPlayer::update_quality_from_variant(std::string_view variant) {
    // Only ABR (`quality="auto"`) follows the stream; a pinned variant ignores ABR changes.
    if (requested_quality_ != "auto" || !state_.ready) {
        return;
    }
    if (current_variant_ == variant) {
        return;
    }
    current_variant_ = std::string(variant);
    state_.variant = current_variant_;
    MediaEvent event;
    event.kind = MediaEventKind::QualityChange;
    event.quality = state_.quality;
    event.variant = state_.variant;
    emit(std::move(event));
}

void MediaPlayer::update_audio_track_from_sample(std::string_view track) {
    if (!state_.ready || track.empty() || current_audio_track_ == track) {
        return;
    }
    current_audio_track_ = std::string(track);
    state_.audio_track = current_audio_track_;
    MediaEvent event;
    event.kind = MediaEventKind::AudioTrackChange;
    event.audio_track = current_audio_track_;
    emit(std::move(event));
}

void MediaPlayer::refresh_from_sample(const MediaSample& sample, double now) {
    state_.buffered = sample.buffered;
    update_quality_from_variant(sample.abr_variant);
    update_audio_track_from_sample(sample.audio_track);

    const double end = state_.is_live ? sample.live_edge : state_.duration;
    const bool waiting_for_data =
        sample.buffering ||
        (state_.playing && sample.buffered <= state_.position + 1e-6 && sample.buffered < end);
    const bool buffering = state_.playing && waiting_for_data;
    if (buffering != state_.buffering) {
        state_.buffering = buffering;
        MediaEvent event;
        event.kind = MediaEventKind::Buffering;
        event.buffering = buffering;
        emit(std::move(event));
    }

    // Progress: track the latest observed buffered value for stall detection, and emit a
    // rate-limited `onProgress` when the value moved since the last report.
    if (sample.buffered > last_progress_value_ + 1e-9) {
        last_progress_value_ = sample.buffered;
        last_progress_at_ = now;
    }
    const bool stalled = state_.playing && !state_.ended &&
                         (now - last_progress_at_ >= config_.stall_threshold_seconds) &&
                         sample.buffered < end;
    if (stalled != state_.stalled) {
        state_.stalled = stalled;
        MediaEvent event;
        event.kind = MediaEventKind::Stalled;
        event.stalled = stalled;
        emit(std::move(event));
    }
    emit_progress(now);
    emit_time_update(now);
}

void MediaPlayer::tick() {
    if (!mounted_ || handle_ == 0) {
        return;
    }
    reevaluate_governor();
    const double now = now_seconds();
    MediaSample sample = provider_->sample(handle_, now);

    if (state_.is_live) {
        state_.seekable_start = sample.window_start;
        state_.seekable_end = sample.window_end;
        if (!state_.playing && ever_played_ && state_.position < sample.window_start) {
            // Paused live stream: the window moved past the pause point. Resume at the oldest
            // available point with one `onSeeked` (docs/specs/media-components-v1.md section 8.1).
            state_.position = sample.window_start;
            state_.playing = true;
            last_tick_at_ = now;
            last_progress_at_ = now;
            last_time_update_at_ = now;
            MediaEvent playing;
            playing.kind = MediaEventKind::PlayingChange;
            playing.playing = true;
            emit(std::move(playing));
            MediaEvent seeked;
            seeked.kind = MediaEventKind::Seeked;
            seeked.position = state_.position;
            seeked.live_latency = std::max(0.0, sample.live_edge - state_.position);
            emit(std::move(seeked));
        }
    } else {
        state_.seekable_start = 0.0;
        state_.seekable_end = state_.duration;
        state_.live_latency.reset();
    }

    const double dt = now - last_tick_at_;
    last_tick_at_ = now;
    if (state_.playing && dt > 0.0) {
        state_.position += dt * state_.rate;
        if (state_.is_live) {
            state_.position = std::min(state_.position, sample.live_edge);
        } else if (state_.duration > 0.0 && state_.position >= state_.duration) {
            if (loop_) {
                state_.position = std::fmod(state_.position, state_.duration);
                if (state_.position < 0.0) {
                    state_.position += state_.duration;
                }
            } else {
                state_.position = state_.duration;
                state_.playing = false;
                state_.ended = true;
                state_.buffering = false;
                MediaEvent playing;
                playing.kind = MediaEventKind::PlayingChange;
                playing.playing = false;
                emit(std::move(playing));
                if (!ended_emitted_) {
                    ended_emitted_ = true;
                    MediaEvent ended;
                    ended.kind = MediaEventKind::Ended;
                    emit(std::move(ended));
                }
            }
        }
    }
    if (state_.is_live) {
        state_.live_latency = std::max(0.0, sample.live_edge - state_.position);
    }
    refresh_from_sample(sample, now);
}

} // namespace tessera::ui::media

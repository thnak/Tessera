// SPDX-License-Identifier: MIT

#include "tessera/diagnostics/log.hpp"
#include "tessera/ui/media/media_player.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace tessera::ui::media {
namespace {

MediaEvent playing_event(bool playing) {
    MediaEvent event;
    event.kind = MediaEventKind::PlayingChange;
    event.playing = playing;
    return event;
}

MediaEvent position_event(MediaEventKind kind, double position) {
    MediaEvent event;
    event.kind = kind;
    event.position = position;
    return event;
}

} // namespace

MediaPlayer::MediaPlayer(MediaElementKind kind, MediaProvider& provider, runtime::Clock& clock,
                         MediaResourceGovernor& governor, MediaPlayerConfig config,
                         diagnostics::Logger* logger)
    : kind_(kind),
      provider_(&provider),
      clock_(&clock),
      governor_(&governor),
      logger_(logger),
      config_(std::move(config)) {
    state_.poster_visible = true;
    preload_state_.requested = preload_;
    preload_state_.effective = PreloadMode::None;
}

MediaPlayer::~MediaPlayer() {
    if (mounted_) {
        unmount();
    }
}

void MediaPlayer::set_event_handler(EventHandler handler) {
    on_event_ = std::move(handler);
}

void MediaPlayer::emit(MediaEvent event) {
    if (on_event_) {
        on_event_(event);
    }
}

double MediaPlayer::now_seconds() const {
    return clock_->now_seconds();
}

void MediaPlayer::emit_ready() {
    if (ready_emitted_) {
        return;
    }
    ready_emitted_ = true;
    MediaEvent event;
    event.kind = MediaEventKind::Ready;
    event.duration = info_.duration;
    event.width = info_.width;
    event.height = info_.height;
    event.is_live = info_.is_live;
    event.qualities = info_.qualities;
    event.audio_tracks = info_.audio_tracks;
    emit(std::move(event));
}

void MediaPlayer::close_source() {
    opening_.reset();
    state_.opening = false;
    close_outputs();
    if (handle_ != 0) {
        provider_->close(handle_);
        handle_ = 0;
    }
    if (holds_decoder_slot_) {
        governor_->release_decoder(config_.id);
        holds_decoder_slot_ = false;
    }
}

void MediaPlayer::reset_for_open() {
    const bool was_mounted = state_.mounted;
    const double rate = state_.rate;
    const double volume = state_.volume;
    const bool muted = state_.muted;
    state_ = MediaPlayerState{};
    state_.mounted = was_mounted;
    state_.rate = rate;
    state_.volume = volume;
    state_.muted = muted;
    state_.poster_visible = true;
    preload_state_ = MediaPreloadState{};
    preload_state_.requested = preload_;
    preload_state_.effective = PreloadMode::None;
    preload_state_.poster_visible = true;
    info_ = MediaInfo{};
    ready_emitted_ = false;
    ended_emitted_ = false;
    error_emitted_ = false;
    streaming_source_ = false;
    current_variant_.clear();
    current_audio_track_.clear();
    state_.quality = requested_quality_;
    ever_played_ = false;
    play_when_ready_ = false;
    autostart_ = false;
    seek_when_ready_.reset();
    last_error_.reset();
    const double now = now_seconds();
    opened_at_ = now;
    last_tick_at_ = now;
    last_progress_at_ = now;
    last_time_update_at_ = now;
    last_progress_event_at_ = now;
    last_progress_value_ = 0.0;
    last_event_buffered_ = 0.0;
}

std::vector<MediaSource> MediaPlayer::single_source(std::string src, std::string type) {
    return {MediaSource{std::move(src), std::move(type)}};
}

void MediaPlayer::log_preload_downgrade(PreloadDowngradeReason reason) {
    if (logger_ == nullptr) {
        return;
    }
    std::string message = "TESSERA_MEDIA_PRELOAD_DOWNGRADED: player=";
    message += config_.id;
    message += " reason=";
    message += preload_downgrade_reason_name(reason);
    message += " from=auto to=metadata";
    (void)logger_->log(diagnostics::LogLevel::Warn, diagnostics::LogCategory::Audio,
                       std::move(message));
}

void MediaPlayer::downgrade_to_metadata(PreloadDowngradeReason reason) {
    if (handle_ == 0 || preload_state_.effective != PreloadMode::Auto) {
        return;
    }
    provider_->trim_prefetch(handle_);
    if (outputs_.video != nullptr) {
        // The preloaded picture and the queue go back with the rest of the prefetch.
        if (scheduler_.current() != nullptr) {
            ++frame_serial_;
        }
        scheduler_.clear(*outputs_.video);
        begin_epoch(state_.position, now_seconds());
        (void)provider_->seek(handle_, state_.position, epoch_);
    }
    if (holds_decoder_slot_) {
        governor_->release_decoder(config_.id);
        holds_decoder_slot_ = false;
    }
    preload_state_.effective = PreloadMode::Metadata;
    preload_state_.decoder_created = false;
    preload_state_.first_frame_decoded = false;
    preload_state_.media_segment_fetched = false;
    preload_state_.poster_visible = true;
    preload_state_.prefetch_trimmed = true;
    state_.poster_visible = true;
    const MediaSample sample = provider_->sample(handle_, now_seconds());
    state_.buffered = sample.buffered;
    last_progress_value_ = sample.buffered;
    last_event_buffered_ = sample.buffered;
    state_.buffering = false;
    log_preload_downgrade(reason);
}

void MediaPlayer::reevaluate_governor() {
    if (!mounted_ || handle_ == 0 || preload_ != PreloadMode::Auto ||
        preload_state_.effective != PreloadMode::Auto || state_.playing) {
        return;
    }
    if (config_.hidden) {
        downgrade_to_metadata(PreloadDowngradeReason::Hidden);
    } else if (governor_->resources_short()) {
        downgrade_to_metadata(PreloadDowngradeReason::ResourcesShort);
    } else if (governor_->decoder_limit() != 0 &&
               governor_->active_decoders() > governor_->decoder_limit()) {
        downgrade_to_metadata(PreloadDowngradeReason::DecoderLimit);
    }
}

void MediaPlayer::set_hidden(bool hidden) {
    config_.hidden = hidden;
    if (hidden) {
        reevaluate_governor();
    }
    if (handle_ != 0) {
        sync_running();
    }
}

std::expected<void, MediaError> MediaPlayer::ensure_decoding() {
    if (handle_ == 0) {
        return std::unexpected(
            MediaError{MediaErrorCode::SourceNotFound, "no open source to decode"});
    }
    if (preload_state_.decoder_created) {
        return {};
    }
    bool acquired_now = false;
    if (!holds_decoder_slot_) {
        const std::optional<PreloadDowngradeReason> refused =
            governor_->acquire_decoder(config_.id, /*hidden=*/false);
        if (refused) {
            return std::unexpected(
                MediaError{MediaErrorCode::DecodeFailed,
                           std::string("decoder unavailable: ") +
                               std::string(preload_downgrade_reason_name(*refused))});
        }
        holds_decoder_slot_ = true;
        acquired_now = true;
    }
    std::expected<void, MediaError> started = provider_->start_decoding(handle_);
    if (!started) {
        if (acquired_now) {
            governor_->release_decoder(config_.id);
            holds_decoder_slot_ = false;
        }
        return started;
    }
    preload_state_.effective = PreloadMode::Auto;
    preload_state_.decoder_created = true;
    preload_state_.first_frame_decoded = true;
    preload_state_.media_segment_fetched = streaming_source_;
    preload_state_.poster_visible = false;
    state_.poster_visible = false;
    return {};
}

std::expected<void, MediaError> MediaPlayer::set_playing(bool playing) {
    return playing ? play() : pause();
}

std::expected<void, MediaError> MediaPlayer::set_position(double position) {
    return seek(position);
}

std::expected<void, MediaError> MediaPlayer::play() {
    if (!mounted_) {
        const std::expected<void, MediaError> mounted = mount();
        if (!mounted) {
            return mounted;
        }
    }
    if (state_.playing) {
        return {};
    }
    if (opening_) {
        play_when_ready_ = true;
        return {};
    }
    if (handle_ == 0) {
        reset_for_open();
        const std::expected<void, MediaError> opened =
            open_source_sequence(PreloadMode::Auto, /*for_play=*/true);
        if (!opened) {
            return opened;
        }
        if (opening_) {
            play_when_ready_ = true;
            return {};
        }
    }
    std::expected<void, MediaError> decoding = ensure_decoding();
    if (!decoding) {
        report_error(decoding.error());
        return decoding;
    }
    const double now = now_seconds();
    if (state_.ended) {
        state_.ended = false;
        ended_emitted_ = false;
        if (!state_.is_live) {
            begin_epoch(0.0, now);
            if (std::expected<void, MediaError> moved = provider_->seek(handle_, 0.0, epoch_);
                !moved) {
                fail_session(moved.error());
                return moved;
            }
        }
    }
    if (state_.is_live) {
        const MediaSample sample = provider_->sample(handle_, now);
        if (state_.position < sample.window_start) {
            state_.position = sample.window_start;
        }
        state_.live_latency = std::max(0.0, sample.live_edge - state_.position);
    }
    state_.playing = true;
    ever_played_ = true;
    last_tick_at_ = now;
    last_progress_at_ = now;
    last_time_update_at_ = now;
    if (std::expected<void, MediaError> restored = restore_audio(now); !restored) {
        fail_session(restored.error());
        return restored;
    }
    media_clock_.set_position(state_.position, now);
    sync_running();
    emit(playing_event(true));
    return {};
}

std::expected<void, MediaError> MediaPlayer::pause() {
    play_when_ready_ = false;
    autostart_ = false;
    if (!mounted_ || !state_.playing) {
        return {};
    }
    // The picture and the position stop where the sound does, not where the last tick was.
    advance_position(now_seconds(), kInfiniteDuration);
    if (!state_.playing) {
        return {}; // that was the end
    }
    state_.playing = false;
    sync_running();
    emit(playing_event(false));
    return {};
}

std::expected<void, MediaError> MediaPlayer::seek(double position) {
    if (!mounted_ || handle_ == 0) {
        return std::unexpected(
            MediaError{MediaErrorCode::SourceNotFound, "seek needs an open source"});
    }
    if (!std::isfinite(position)) {
        return std::unexpected(
            MediaError{MediaErrorCode::UnsupportedFormat, "seek position is not finite"});
    }
    if (opening_) {
        seek_when_ready_ = position;
        return {};
    }
    const double now = now_seconds();
    const MediaSample sample = provider_->sample(handle_, now);
    double target = position;
    if (state_.is_live) {
        target = std::clamp(position, sample.window_start, sample.window_end);
    } else {
        target = std::clamp(position, 0.0, state_.duration);
    }
    emit(position_event(MediaEventKind::Seeking, target));
    begin_epoch(target, now);
    std::expected<void, MediaError> moved = provider_->seek(handle_, target, epoch_);
    if (!moved) {
        return moved;
    }
    state_.ended = false;
    ended_emitted_ = false;
    if (state_.is_live) {
        state_.live_latency = std::max(0.0, sample.live_edge - target);
    }
    last_tick_at_ = now;
    emit(position_event(MediaEventKind::Seeked, target));
    return {};
}

std::expected<void, MediaError> MediaPlayer::seek_to_live() {
    if (!mounted_ || handle_ == 0) {
        return std::unexpected(
            MediaError{MediaErrorCode::SourceNotFound, "seek_to_live needs an open source"});
    }
    if (!state_.is_live) {
        return std::unexpected(MediaError{MediaErrorCode::UnsupportedFormat, "source is not live"});
    }
    const MediaSample sample = provider_->sample(handle_, now_seconds());
    return seek(sample.live_edge);
}

} // namespace tessera::ui::media

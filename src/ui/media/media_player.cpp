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
}

std::expected<void, MediaError> MediaPlayer::open_source_sequence(PreloadMode requested,
                                                                  bool for_play) {
    if (requested == PreloadMode::None && !for_play) {
        preload_state_.effective = PreloadMode::None;
        preload_state_.source_opened = false;
        preload_state_.poster_visible = true;
        state_.poster_visible = true;
        state_.ready = false;
        state_.error = false;
        return {};
    }

    MediaError last_error{MediaErrorCode::SourceNotFound, "no playable source"};
    bool attempted = false;
    for (const MediaSource& source : sources_) {
        if (provider_->can_decode(source) == DecodeSupport::No) {
            continue;
        }
        attempted = true;
        PreloadMode mode = requested == PreloadMode::None ? PreloadMode::Auto : requested;
        std::optional<PreloadDowngradeReason> downgrade;
        if (mode == PreloadMode::Auto) {
            const bool hidden = for_play ? false : config_.hidden;
            const std::optional<PreloadDowngradeReason> refused =
                governor_->acquire_decoder(config_.id, hidden);
            if (refused) {
                downgrade = refused;
                mode = PreloadMode::Metadata;
            } else {
                holds_decoder_slot_ = true;
            }
        }
        const double now = now_seconds();
        std::expected<MediaOpenOutcome, MediaError> opened = provider_->open(source, mode, now);
        if (!opened) {
            if (holds_decoder_slot_) {
                governor_->release_decoder(config_.id);
                holds_decoder_slot_ = false;
            }
            last_error = opened.error();
            continue;
        }
        handle_ = opened->handle;
        opened_at_ = now;
        info_ = opened->info;
        streaming_source_ = opened->streaming;
        preload_state_.requested = preload_;
        preload_state_.effective = mode;
        preload_state_.source_opened = true;
        preload_state_.network_activity = opened->network_activity;
        preload_state_.metadata_fetched = opened->metadata_fetched;
        preload_state_.decoder_created = opened->decoder_created;
        preload_state_.first_frame_decoded = opened->first_frame_decoded;
        preload_state_.media_segment_fetched = opened->media_segment_fetched;
        preload_state_.poster_visible = !opened->first_frame_decoded;
        preload_state_.prefetch_trimmed = false;
        state_.poster_visible = preload_state_.poster_visible;
        state_.ready = true;
        state_.error = false;
        state_.is_live = info_.is_live;
        state_.duration = info_.duration;
        state_.seekable_start = 0.0;
        state_.seekable_end = info_.is_live ? kInfiniteDuration : info_.duration;
        const MediaSample sample = provider_->sample(handle_, now);
        state_.buffered = sample.buffered;
        last_progress_value_ = sample.buffered;
        last_event_buffered_ = sample.buffered;
        if (info_.is_live) {
            state_.seekable_start = sample.window_start;
            state_.seekable_end = sample.window_end;
            state_.position = std::clamp(sample.live_edge - info_.live_latency_seconds,
                                         sample.window_start, sample.window_end);
            state_.live_latency = std::max(0.0, sample.live_edge - state_.position);
        } else {
            state_.position = 0.0;
        }
        if (info_.qualities.empty()) {
            requested_quality_ = "auto";
        } else if (requested_quality_ != "auto") {
            const auto pinned = std::find_if(
                info_.qualities.begin(), info_.qualities.end(),
                [this](const QualityVariant& variant) { return variant.id == requested_quality_; });
            if (pinned == info_.qualities.end()) {
                requested_quality_ = "auto";
            }
        }
        state_.quality = requested_quality_;
        current_variant_ = requested_quality_ == "auto" ? sample.abr_variant : requested_quality_;
        state_.variant = current_variant_;
        current_audio_track_ = sample.audio_track;
        state_.audio_track = current_audio_track_;
        if (requested_audio_track_) {
            const auto chosen = std::find_if(info_.audio_tracks.begin(), info_.audio_tracks.end(),
                                             [this](const AudioRendition& rendition) {
                                                 return rendition.id == *requested_audio_track_;
                                             });
            if (chosen != info_.audio_tracks.end() &&
                provider_->select_audio_track(handle_, *requested_audio_track_)) {
                current_audio_track_ = *requested_audio_track_;
                state_.audio_track = current_audio_track_;
            }
        }
        last_tick_at_ = now;
        last_progress_at_ = now;
        last_time_update_at_ = now;
        last_progress_event_at_ = now;
        emit_ready();
        if (downgrade) {
            // The source was opened in the metadata state (no decoder, no prefetch), so there is
            // nothing to trim; the one diagnostic records the lowered preload.
            log_preload_downgrade(*downgrade);
        }
        return {};
    }

    if (!attempted) {
        last_error = MediaError{MediaErrorCode::SourceNotFound, "no playable source"};
    }
    state_.ready = false;
    state_.error = true;
    last_error_ = last_error;
    if (!error_emitted_) {
        error_emitted_ = true;
        MediaEvent event;
        event.kind = MediaEventKind::Error;
        event.error = last_error;
        emit(std::move(event));
    }
    return std::unexpected(last_error);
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
    if (handle_ == 0) {
        reset_for_open();
        const std::expected<void, MediaError> opened =
            open_source_sequence(PreloadMode::Auto, /*for_play=*/true);
        if (!opened) {
            return opened;
        }
    }
    std::expected<void, MediaError> decoding = ensure_decoding();
    if (!decoding) {
        state_.error = true;
        last_error_ = decoding.error();
        if (!error_emitted_) {
            error_emitted_ = true;
            MediaEvent event;
            event.kind = MediaEventKind::Error;
            event.error = last_error_.value();
            emit(std::move(event));
        }
        return decoding;
    }
    const double now = now_seconds();
    if (state_.ended) {
        state_.ended = false;
        ended_emitted_ = false;
        state_.position = state_.is_live ? state_.position : 0.0;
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
    emit(playing_event(true));
    return {};
}

std::expected<void, MediaError> MediaPlayer::pause() {
    if (!mounted_ || !state_.playing) {
        return {};
    }
    state_.playing = false;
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
    const double now = now_seconds();
    const MediaSample sample = provider_->sample(handle_, now);
    double target = position;
    if (state_.is_live) {
        target = std::clamp(position, sample.window_start, sample.window_end);
    } else {
        target = std::clamp(position, 0.0, state_.duration);
    }
    emit(position_event(MediaEventKind::Seeking, target));
    std::expected<void, MediaError> moved = provider_->seek(handle_, target);
    if (!moved) {
        return moved;
    }
    state_.position = target;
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

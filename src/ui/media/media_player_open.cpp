// SPDX-License-Identifier: MIT
//
// Opening half of `MediaPlayer`: the ordered source list with fallback (#1301), the preload mode
// the governor allows, and the pending open every real provider answers with.

#include "tessera/ui/media/media_player.hpp"

#include <algorithm>
#include <utility>

namespace tessera::ui::media {

std::expected<void, MediaError>
MediaPlayer::open_source_sequence(PreloadMode requested, bool for_play, std::size_t first) {
    if (requested == PreloadMode::None && !for_play) {
        preload_state_.effective = PreloadMode::None;
        preload_state_.source_opened = false;
        preload_state_.poster_visible = true;
        state_.poster_visible = true;
        state_.ready = false;
        state_.error = false;
        return {};
    }

    MediaError last_error =
        last_error_.value_or(MediaError{MediaErrorCode::SourceNotFound, "no playable source"});
    for (std::size_t index = first; index < sources_.size(); ++index) {
        const MediaSource& source = sources_[index];
        if (provider_->can_decode(source) == DecodeSupport::No) {
            continue;
        }
        PreloadMode mode = requested == PreloadMode::None ? PreloadMode::Auto : requested;
        std::optional<PreloadDowngradeReason> downgrade;
        if (mode == PreloadMode::Auto) {
            const bool hidden = for_play ? false : config_.hidden;
            downgrade = governor_->acquire_decoder(config_.id, hidden);
            if (downgrade) {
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
        create_outputs();
        if (opened->pending) {
            opening_ = Opening{index, requested, mode, for_play, downgrade};
            state_.opening = true;
            return {};
        }
        finish_open(*opened, mode, downgrade, now);
        return {};
    }

    report_error(last_error);
    return std::unexpected(last_error);
}

void MediaPlayer::poll_opening() {
    std::optional<std::expected<MediaOpenOutcome, MediaError>> result =
        provider_->poll_open(handle_);
    if (!result) {
        return;
    }
    const Opening opening = *opening_;
    opening_.reset();
    state_.opening = false;
    if (*result) {
        finish_open(**result, opening.mode, opening.downgrade, now_seconds());
        run_when_ready();
        return;
    }
    // The provider dropped the handle with its error; only our side is left to undo.
    handle_ = 0;
    close_outputs();
    if (holds_decoder_slot_) {
        governor_->release_decoder(config_.id);
        holds_decoder_slot_ = false;
    }
    last_error_ = result->error();
    if (open_source_sequence(opening.requested, opening.for_play, opening.source + 1) &&
        !opening_) {
        run_when_ready();
    }
}

// What was asked while the source was opening: a seek, then a play.
void MediaPlayer::run_when_ready() {
    if (const std::optional<double> target = std::exchange(seek_when_ready_, std::nullopt)) {
        (void)seek(*target);
    }
    if (std::exchange(autostart_, false)) {
        if (info_.audio && !state_.muted) {
            play_when_ready_ = false;
            log_once(autoplay_logged_, "TESSERA_MEDIA_AUTOPLAY_BLOCKED",
                     "a source with sound starts by itself only when muted");
            MediaEvent event;
            event.kind = MediaEventKind::PlayingChange;
            emit(std::move(event));
        } else {
            play_when_ready_ = true;
        }
    }
    if (std::exchange(play_when_ready_, false)) {
        (void)play();
    }
}

void MediaPlayer::finish_open(const MediaOpenOutcome& opened, PreloadMode mode,
                              std::optional<PreloadDowngradeReason> downgrade, double now) {
    opened_at_ = now;
    last_error_.reset();
    info_ = opened.info;
    streaming_source_ = opened.streaming;
    preload_state_.requested = preload_;
    preload_state_.effective = mode;
    preload_state_.source_opened = true;
    preload_state_.network_activity = opened.network_activity;
    preload_state_.metadata_fetched = opened.metadata_fetched;
    preload_state_.decoder_created = opened.decoder_created;
    preload_state_.first_frame_decoded = opened.first_frame_decoded;
    preload_state_.media_segment_fetched = opened.media_segment_fetched;
    preload_state_.poster_visible = !opened.first_frame_decoded;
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
    media_clock_.set_position(state_.position, now);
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
    if (const std::optional<double> start = std::exchange(start_position_, std::nullopt);
        start && !info_.is_live && *start > 0.0) {
        const double target = std::clamp(*start, 0.0, state_.duration);
        begin_epoch(target, now);
        (void)provider_->seek(handle_, target, epoch_);
    }
}

void MediaPlayer::report_error(MediaError error) {
    state_.ready = false;
    state_.error = true;
    state_.opening = false;
    state_.poster_visible = true;
    preload_state_.poster_visible = true;
    play_when_ready_ = false;
    autostart_ = false;
    seek_when_ready_.reset();
    last_error_ = error;
    if (error_emitted_) {
        return;
    }
    error_emitted_ = true;
    MediaEvent event;
    event.kind = MediaEventKind::Error;
    event.error = std::move(error);
    emit(std::move(event));
}

} // namespace tessera::ui::media

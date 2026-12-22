// SPDX-License-Identifier: MIT

#include "tessera/ui/media/media_player.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace tessera::ui::media {
namespace {

// 1x only until a time-stretch exists (`playback_rate_supported`), which hides the menu.
constexpr std::array<double, 1> kRateMenu = {1.0};

} // namespace

std::expected<void, MediaError> MediaPlayer::set_quality(std::string quality) {
    if (!state_.ready) {
        requested_quality_ = quality;
        state_.quality = quality;
        return {};
    }
    if (!info_.qualities.empty()) {
        if (quality != "auto") {
            const auto found = std::find_if(
                info_.qualities.begin(), info_.qualities.end(),
                [&quality](const QualityVariant& variant) { return variant.id == quality; });
            if (found == info_.qualities.end()) {
                return std::unexpected(MediaError{MediaErrorCode::UnsupportedFormat,
                                                  "unknown quality variant " + quality});
            }
        }
    } else {
        // Progressive sources ignore the quality prop (spec section 3): stay on ABR / auto.
        quality = "auto";
    }
    std::string variant = quality;
    if (quality == "auto" && handle_ != 0) {
        const MediaSample sample = provider_->sample(handle_, now_seconds());
        variant = sample.abr_variant;
    }
    const std::string old_quality = state_.quality;
    const std::string old_variant = current_variant_;
    requested_quality_ = quality;
    state_.quality = quality;
    current_variant_ = variant;
    state_.variant = variant;
    if (old_quality != state_.quality || old_variant != current_variant_) {
        MediaEvent event;
        event.kind = MediaEventKind::QualityChange;
        event.quality = state_.quality;
        event.variant = state_.variant;
        emit(std::move(event));
    }
    return {};
}

std::expected<void, MediaError> MediaPlayer::set_audio_track(std::optional<std::string> track) {
    if (!state_.ready || handle_ == 0) {
        requested_audio_track_ = std::move(track);
        state_.audio_track = requested_audio_track_.value_or("");
        return {};
    }
    if (info_.audio_tracks.empty()) {
        requested_audio_track_ = std::move(track);
        return {}; // progressive source: ignored (spec section 3)
    }
    std::string target;
    if (track) {
        target = *track;
    } else {
        target = info_.audio_tracks.front().id;
    }
    const auto found =
        std::find_if(info_.audio_tracks.begin(), info_.audio_tracks.end(),
                     [&target](const AudioRendition& rendition) { return rendition.id == target; });
    if (found == info_.audio_tracks.end()) {
        return std::unexpected(
            MediaError{MediaErrorCode::UnsupportedFormat, "unknown audio rendition " + target});
    }
    std::expected<void, MediaError> selected = provider_->select_audio_track(handle_, target);
    if (!selected) {
        return selected;
    }
    requested_audio_track_ = track;
    if (current_audio_track_ != target) {
        current_audio_track_ = target;
        state_.audio_track = target;
        MediaEvent event;
        event.kind = MediaEventKind::AudioTrackChange;
        event.audio_track = target;
        emit(std::move(event));
    }
    return {};
}

bool MediaPlayer::set_rate(double rate) {
    if (!playback_rate_supported(rate)) {
        log_once(rate_logged_, "TESSERA_MEDIA_RATE_UNSUPPORTED",
                 "only 1x playback is supported in this release");
        return false;
    }
    if (rate == state_.rate) {
        return true;
    }
    state_.rate = rate;
    MediaEvent event;
    event.kind = MediaEventKind::RateChange;
    event.rate = rate;
    emit(std::move(event));
    return true;
}

void MediaPlayer::apply_gain() {
    if (outputs_.audio != nullptr) {
        outputs_.audio->set_gain(state_.muted ? 0.0f : static_cast<float>(state_.volume));
    }
}

void MediaPlayer::set_volume(double volume) {
    if (!std::isfinite(volume)) {
        return;
    }
    const double clamped = std::clamp(volume, 0.0, 1.0);
    if (clamped == state_.volume) {
        return;
    }
    state_.volume = clamped;
    MediaEvent event;
    event.kind = MediaEventKind::VolumeChange;
    event.volume = state_.volume;
    event.muted = state_.muted;
    apply_gain();
    emit(std::move(event));
}

void MediaPlayer::set_muted(bool muted) {
    if (muted == state_.muted) {
        return;
    }
    state_.muted = muted;
    MediaEvent event;
    event.kind = MediaEventKind::VolumeChange;
    event.volume = state_.volume;
    event.muted = state_.muted;
    apply_gain();
    emit(std::move(event));
}

void MediaPlayer::set_loop(bool loop) {
    loop_ = loop;
}

std::span<const double> MediaPlayer::rate_menu_values() noexcept {
    return kRateMenu;
}

bool MediaPlayer::live_button_pressed() const noexcept {
    return state_.is_live && state_.live_latency.has_value() &&
           *state_.live_latency <= config_.live_edge_tolerance_seconds;
}

std::vector<MediaMenuItem> MediaPlayer::quality_menu_items() const {
    std::vector<MediaMenuItem> items;
    items.push_back(MediaMenuItem{"auto", "Auto", requested_quality_ == "auto"});
    for (const QualityVariant& variant : info_.qualities) {
        MediaMenuItem item;
        item.id = variant.id;
        if (variant.width > 0 && variant.height > 0) {
            item.label = std::to_string(variant.width) + "x" + std::to_string(variant.height);
        } else {
            item.label = variant.id;
        }
        item.selected = requested_quality_ == variant.id;
        items.push_back(std::move(item));
    }
    return items;
}

std::vector<MediaMenuItem> MediaPlayer::audio_track_menu_items() const {
    std::vector<MediaMenuItem> items;
    for (const AudioRendition& rendition : info_.audio_tracks) {
        MediaMenuItem item;
        item.id = rendition.id;
        item.label = !rendition.label.empty()
                         ? rendition.label
                         : (!rendition.language.empty() ? rendition.language : rendition.id);
        item.selected = current_audio_track_ == rendition.id;
        items.push_back(std::move(item));
    }
    return items;
}

} // namespace tessera::ui::media

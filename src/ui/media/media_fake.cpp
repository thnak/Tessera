// SPDX-License-Identifier: MIT

#include "tessera/ui/media/media_fake.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::media {
namespace {

// A source's `type` is a hint; match on the `src` when `type` is empty, and on both when the
// caller listed a type so a codec-specific candidate is distinguishable.
bool source_matches(const MediaSource& spec, const MediaSource& requested) {
    if (spec.src != requested.src) {
        return false;
    }
    return requested.type.empty() || spec.type == requested.type;
}

} // namespace

void FakeMediaProvider::add_source(FakeSourceSpec spec) {
    sources_.push_back(std::move(spec));
}

void FakeMediaProvider::clear_sources() {
    sources_.clear();
    handles_.clear();
    counters_ = {};
    next_handle_ = 1;
}

const FakeSourceSpec* FakeMediaProvider::find_spec(const MediaSource& source) const noexcept {
    for (const FakeSourceSpec& spec : sources_) {
        if (source_matches(spec.source, source)) {
            return &spec;
        }
    }
    return nullptr;
}

FakeMediaProvider::HandleState* FakeMediaProvider::find_handle(MediaHandle handle) noexcept {
    for (HandleState& state : handles_) {
        if (state.handle == handle) {
            return &state;
        }
    }
    return nullptr;
}

const FakeMediaProvider::HandleState*
FakeMediaProvider::find_handle(MediaHandle handle) const noexcept {
    for (const HandleState& state : handles_) {
        if (state.handle == handle) {
            return &state;
        }
    }
    return nullptr;
}

double FakeMediaProvider::elapsed_at(const HandleState& state, double now_seconds) noexcept {
    const double elapsed = now_seconds - state.opened_at_seconds;
    return elapsed > 0.0 ? elapsed : 0.0;
}

double FakeMediaProvider::buffered_at(const FakeSourceSpec& spec, double elapsed) noexcept {
    double effective = elapsed;
    if (spec.stall_after_seconds >= 0.0 && elapsed > spec.stall_after_seconds) {
        const double stalled_for =
            std::min(elapsed - spec.stall_after_seconds, spec.stall_duration_seconds);
        effective -= stalled_for;
    }
    double buffered = spec.buffered_start + spec.buffered_rate * effective;
    if (!spec.is_live && spec.duration > 0.0) {
        buffered = std::min(buffered, spec.duration);
    }
    return buffered;
}

DecodeSupport FakeMediaProvider::can_decode(const MediaSource& source) const {
    const FakeSourceSpec* spec = find_spec(source);
    if (spec == nullptr) {
        return DecodeSupport::No;
    }
    return spec->can_decode;
}

std::expected<MediaOpenOutcome, MediaError>
FakeMediaProvider::open(const MediaSource& source, PreloadMode mode, double now_seconds) {
    ++counters_.opens;
    if (mode == PreloadMode::None) {
        return std::unexpected(
            MediaError{MediaErrorCode::UnsupportedFormat, "preload none must not open a source"});
    }
    const FakeSourceSpec* spec = find_spec(source);
    if (spec == nullptr) {
        return std::unexpected(
            MediaError{MediaErrorCode::SourceNotFound, "no source registered for " + source.src});
    }
    if (spec->can_decode == DecodeSupport::No) {
        return std::unexpected(MediaError{MediaErrorCode::UnsupportedFormat,
                                          "the provider cannot decode " + source.src});
    }
    const bool pending = spec->open_delay_seconds > 0.0;
    if (spec->open_error && !pending) {
        return std::unexpected(*spec->open_error);
    }

    HandleState state;
    state.handle = next_handle_++;
    state.spec_index = static_cast<std::size_t>(spec - sources_.data());
    state.open_mode = mode;
    state.opened_at_seconds = now_seconds;
    state.pending_open = pending;
    handles_.push_back(std::move(state));
    if (pending) {
        MediaOpenOutcome outcome;
        outcome.handle = handles_.back().handle;
        outcome.pending = true;
        return outcome;
    }
    return finish_open(handles_.back());
}

MediaOpenOutcome FakeMediaProvider::finish_open(HandleState& state) {
    const FakeSourceSpec& spec = sources_[state.spec_index];
    MediaOpenOutcome outcome;
    outcome.handle = state.handle;
    outcome.metadata_fetched = true;
    outcome.network_activity = true;
    outcome.streaming = spec.stream != MediaStreamKind::Progressive;
    outcome.info.duration = spec.is_live ? kInfiniteDuration : spec.duration;
    const bool swapped = rendering::gpu::swaps_axes(spec.turn);
    outcome.info.width = swapped ? spec.height : spec.width;
    outcome.info.height = swapped ? spec.width : spec.height;
    outcome.info.is_live = spec.is_live;
    outcome.info.qualities = spec.qualities;
    outcome.info.audio_tracks = spec.audio_tracks;
    outcome.info.audio = spec.audio;
    outcome.info.live_latency_seconds = spec.live_latency_seconds;
    ++counters_.metadata_fetches;
    if (state.open_mode == PreloadMode::Auto) {
        create_decoder(state);
        outcome.decoder_created = true;
        outcome.first_frame_decoded = true;
        outcome.media_segment_fetched = state.media_segment_fetched;
    }
    return outcome;
}

std::expected<void, MediaError> FakeMediaProvider::start_decoding(MediaHandle handle) {
    HandleState* state = find_handle(handle);
    if (state == nullptr) {
        return std::unexpected(
            MediaError{MediaErrorCode::SourceNotFound, "start_decoding on a closed handle"});
    }
    const FakeSourceSpec& spec = sources_[state->spec_index];
    if (spec.decode_error) {
        return std::unexpected(*spec.decode_error);
    }
    if (!state->decoder_created) {
        create_decoder(*state);
    }
    return {};
}

void FakeMediaProvider::trim_prefetch(MediaHandle handle) {
    HandleState* state = find_handle(handle);
    if (state == nullptr) {
        return;
    }
    if (state->decoder_created || state->first_frame_decoded || state->media_segment_fetched) {
        ++counters_.prefetch_trims;
    }
    state->decoder_created = false;
    state->first_frame_decoded = false;
    state->media_segment_fetched = false;
    state->prefetch_trimmed = true;
}

void FakeMediaProvider::close(MediaHandle handle) {
    const auto found =
        std::find_if(handles_.begin(), handles_.end(),
                     [handle](const HandleState& state) { return state.handle == handle; });
    if (found != handles_.end()) {
        handles_.erase(found);
        ++counters_.closes;
    }
}

std::expected<void, MediaError> FakeMediaProvider::select_audio_track(MediaHandle handle,
                                                                      std::string_view track_id) {
    HandleState* state = find_handle(handle);
    if (state == nullptr) {
        return std::unexpected(
            MediaError{MediaErrorCode::SourceNotFound, "select_audio_track on a closed handle"});
    }
    const FakeSourceSpec& spec = sources_[state->spec_index];
    if (spec.audio_error) {
        return std::unexpected(*spec.audio_error);
    }
    const auto found = std::find_if(
        spec.audio_tracks.begin(), spec.audio_tracks.end(),
        [track_id](const AudioRendition& rendition) { return rendition.id == track_id; });
    if (found == spec.audio_tracks.end()) {
        return std::unexpected(MediaError{MediaErrorCode::UnsupportedFormat,
                                          "unknown audio rendition " + std::string(track_id)});
    }
    if (state->selected_audio_track != track_id) {
        state->selected_audio_track = std::string(track_id);
        ++counters_.audio_switches;
    }
    return {};
}

std::expected<void, MediaError> FakeMediaProvider::seek(MediaHandle handle, double position,
                                                        MediaEpoch epoch) {
    HandleState* const state = find_handle(handle);
    if (state == nullptr) {
        return std::unexpected(
            MediaError{MediaErrorCode::SourceNotFound, "seek on a closed handle"});
    }
    const FakeSourceSpec& spec = sources_[state->spec_index];
    state->epoch = epoch;
    state->seek_position = position;
    state->next_audio = position;
    state->next_frame =
        static_cast<std::uint64_t>(std::max(0.0, position * spec.frame_rate + 1e-9));
    state->video_ended = false;
    state->audio_ended = false;
    ++counters_.seeks;
    return {};
}

MediaSample FakeMediaProvider::sample(MediaHandle handle, double now_seconds) const {
    MediaSample sample;
    const HandleState* state = find_handle(handle);
    if (state == nullptr) {
        return sample;
    }
    const FakeSourceSpec& spec = sources_[state->spec_index];
    const double elapsed = elapsed_at(*state, now_seconds);
    sample.buffered = buffered_at(spec, elapsed);
    sample.network_stalled = spec.stall_after_seconds >= 0.0 &&
                             elapsed >= spec.stall_after_seconds &&
                             elapsed < spec.stall_after_seconds + spec.stall_duration_seconds;
    sample.buffering = elapsed < spec.buffering_until_seconds;
    if (state->failed) {
        sample.error = MediaError{MediaErrorCode::DecodeFailed, "the scripted stream is corrupt"};
    }

    if (spec.is_live) {
        sample.live_edge = spec.live_edge_start + elapsed;
        sample.window_end = sample.live_edge;
        sample.window_start = std::max(0.0, sample.live_edge - spec.live_window_seconds);
    } else {
        sample.live_edge = 0.0;
        sample.window_start = 0.0;
        sample.window_end = spec.duration;
    }

    if (!spec.qualities.empty()) {
        sample.abr_variant =
            spec.initial_abr_variant.empty() ? spec.qualities.front().id : spec.initial_abr_variant;
        for (const FakeAbrChange& change : spec.abr_changes) {
            if (elapsed >= change.at_seconds) {
                sample.abr_variant = change.variant;
            }
        }
    }
    if (!spec.audio_tracks.empty()) {
        sample.audio_track = state->selected_audio_track.empty() ? spec.audio_tracks.front().id
                                                                 : state->selected_audio_track;
    }
    return sample;
}

bool FakeMediaProvider::is_open(MediaHandle handle) const noexcept {
    return find_handle(handle) != nullptr;
}

PreloadMode FakeMediaProvider::open_mode(MediaHandle handle) const noexcept {
    const HandleState* state = find_handle(handle);
    return state == nullptr ? PreloadMode::None : state->open_mode;
}

bool FakeMediaProvider::decoder_created(MediaHandle handle) const noexcept {
    const HandleState* state = find_handle(handle);
    return state != nullptr && state->decoder_created;
}

bool FakeMediaProvider::prefetch_trimmed(MediaHandle handle) const noexcept {
    const HandleState* state = find_handle(handle);
    return state != nullptr && state->prefetch_trimmed;
}

std::string_view FakeMediaProvider::selected_audio_track(MediaHandle handle) const noexcept {
    const HandleState* state = find_handle(handle);
    return state == nullptr ? std::string_view{} : std::string_view(state->selected_audio_track);
}

} // namespace tessera::ui::media

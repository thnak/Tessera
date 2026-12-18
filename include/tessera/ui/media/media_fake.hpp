// SPDX-License-Identifier: MIT
//
// `FakeMediaProvider`: the deterministic provider of docs/specs/media-components-v1.md section 9.
// Every outcome the component specifies is reachable with data alone: progressive/HLS/DASH
// sources, manifest variants and audio renditions, a live edge/window, ABR changes on a clock
// timeline, buffered progress with a scripted stall, open/decode/audio failures and source
// fallback. No wall clock, no file, no network, no decoder.

#pragma once

#include "tessera/ui/media/media_provider.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::media {

struct FakeAbrChange {
    double at_seconds = 0.0;
    std::string variant;
};

struct FakeSourceSpec {
    MediaSource source;
    DecodeSupport can_decode = DecodeSupport::Probably;
    MediaStreamKind stream = MediaStreamKind::Progressive;
    double duration = 60.0;
    int width = 1280;
    int height = 720;
    bool is_live = false;
    double live_edge_start = 1000.0;
    double live_window_seconds = 60.0;
    double live_latency_seconds = 4.0;
    std::vector<QualityVariant> qualities;
    std::vector<AudioRendition> audio_tracks;
    std::string initial_abr_variant;
    std::vector<FakeAbrChange> abr_changes;
    // Download progress as a function of seconds since open, frozen during the stall interval.
    double buffered_start = 0.0;
    double buffered_rate = 1.0;
    double stall_after_seconds = -1.0;
    double stall_duration_seconds = 0.0;
    // A source that buffers until this elapsed time (0 = never).
    double buffering_until_seconds = 0.0;
    std::optional<MediaError> open_error;
    std::optional<MediaError> decode_error;
    std::optional<MediaError> audio_error;
};

struct FakeMediaCounters {
    std::size_t opens = 0;
    std::size_t metadata_fetches = 0;
    std::size_t decoders_created = 0;
    std::size_t media_segments_fetched = 0;
    std::size_t prefetch_trims = 0;
    std::size_t closes = 0;
    std::size_t audio_switches = 0;
    std::size_t seeks = 0;
};

class FakeMediaProvider final : public MediaProvider {
public:
    FakeMediaProvider() = default;

    void add_source(FakeSourceSpec spec);
    void clear_sources();

    // --- MediaProvider -------------------------------------------------------------------------

    [[nodiscard]] DecodeSupport can_decode(const MediaSource& source) const override;
    [[nodiscard]] std::expected<MediaOpenOutcome, MediaError>
    open(const MediaSource& source, PreloadMode mode, double now_seconds) override;
    [[nodiscard]] std::expected<void, MediaError> start_decoding(MediaHandle handle) override;
    void trim_prefetch(MediaHandle handle) override;
    void close(MediaHandle handle) override;
    [[nodiscard]] std::expected<void, MediaError>
    select_audio_track(MediaHandle handle, std::string_view track_id) override;
    [[nodiscard]] std::expected<void, MediaError> seek(MediaHandle handle,
                                                       double position) override;
    [[nodiscard]] MediaSample sample(MediaHandle handle, double now_seconds) const override;

    // --- observation ---------------------------------------------------------------------------

    [[nodiscard]] const FakeMediaCounters& counters() const noexcept {
        return counters_;
    }
    [[nodiscard]] std::size_t open_count() const noexcept {
        return counters_.opens;
    }
    [[nodiscard]] std::size_t decoder_count() const noexcept {
        return counters_.decoders_created;
    }
    [[nodiscard]] std::size_t media_segment_count() const noexcept {
        return counters_.media_segments_fetched;
    }
    [[nodiscard]] std::size_t trim_count() const noexcept {
        return counters_.prefetch_trims;
    }
    [[nodiscard]] bool is_open(MediaHandle handle) const noexcept;
    [[nodiscard]] PreloadMode open_mode(MediaHandle handle) const noexcept;
    [[nodiscard]] bool decoder_created(MediaHandle handle) const noexcept;
    [[nodiscard]] bool prefetch_trimmed(MediaHandle handle) const noexcept;
    [[nodiscard]] std::string_view selected_audio_track(MediaHandle handle) const noexcept;

private:
    struct HandleState {
        MediaHandle handle = 0;
        std::size_t spec_index = 0;
        PreloadMode open_mode = PreloadMode::Metadata;
        double opened_at_seconds = 0.0;
        bool decoder_created = false;
        bool first_frame_decoded = false;
        bool media_segment_fetched = false;
        bool prefetch_trimmed = false;
        std::string selected_audio_track;
    };

    [[nodiscard]] const FakeSourceSpec* find_spec(const MediaSource& source) const noexcept;
    [[nodiscard]] HandleState* find_handle(MediaHandle handle) noexcept;
    [[nodiscard]] const HandleState* find_handle(MediaHandle handle) const noexcept;
    [[nodiscard]] static double elapsed_at(const HandleState& state, double now_seconds) noexcept;
    [[nodiscard]] static double buffered_at(const FakeSourceSpec& spec, double elapsed) noexcept;

    std::vector<FakeSourceSpec> sources_;
    std::vector<HandleState> handles_;
    FakeMediaCounters counters_;
    MediaHandle next_handle_ = 1;
};

} // namespace tessera::ui::media

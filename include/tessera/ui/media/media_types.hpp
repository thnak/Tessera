// SPDX-License-Identifier: MIT
//
// `Video` / `AudioPlayer` value types (docs/specs/media-components-v1.md; issue #1793). The
// framework owns the session, source selection, preload policy, live-window handling and the
// component state; a `MediaProvider` does the codec work. The fake provider
// (`media_fake.hpp`) is the deterministic oracle the component tests drive under a
// `ManualClock`.
//
// Live sources report an infinite `duration`; their seekable span is the live window
// `[seekable_start, seekable_end]`, and `live_latency` is the distance behind `live_edge`.

#pragma once

#include "tessera/hal/audio_output.hpp"

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::media {

enum class MediaElementKind : std::uint8_t { Video, AudioPlayer };

// docs/specs/media-components-v1.md section 3.1. `Metadata` is the default: the container header
// or manifest + init segment is read and no decoder is created.
enum class PreloadMode : std::uint8_t { None, Metadata, Auto };

[[nodiscard]] constexpr std::string_view preload_mode_name(PreloadMode mode) noexcept {
    switch (mode) {
    case PreloadMode::None:
        return "none";
    case PreloadMode::Metadata:
        return "metadata";
    case PreloadMode::Auto:
        return "auto";
    }
    return "unknown";
}

// #1301's `can_decode` answer.
enum class DecodeSupport : std::uint8_t { No, Maybe, Probably };

// The source protocol a provider recognizes (`type` may be empty; the provider decides).
enum class MediaStreamKind : std::uint8_t { Progressive, Hls, Dash };

enum class MediaErrorCode : std::uint8_t {
    SourceNotFound,
    Network,
    UnsupportedFormat,
    DecodeFailed,
    PermissionDenied,
    DeviceLost,
};

[[nodiscard]] constexpr std::string_view media_error_code_name(MediaErrorCode code) noexcept {
    switch (code) {
    case MediaErrorCode::SourceNotFound:
        return "source_not_found";
    case MediaErrorCode::Network:
        return "network";
    case MediaErrorCode::UnsupportedFormat:
        return "unsupported_format";
    case MediaErrorCode::DecodeFailed:
        return "decode_failed";
    case MediaErrorCode::PermissionDenied:
        return "permission_denied";
    case MediaErrorCode::DeviceLost:
        return "device_lost";
    }
    return "unknown";
}

struct MediaError {
    MediaErrorCode code = MediaErrorCode::SourceNotFound;
    std::string message;

    [[nodiscard]] friend bool operator==(const MediaError&, const MediaError&) = default;
};

// Why `preload="auto"` was lowered to `metadata` (ADR-138 section 9, issue #1793 decision 2).
enum class PreloadDowngradeReason : std::uint8_t { Hidden, ResourcesShort, DecoderLimit };

[[nodiscard]] constexpr std::string_view
preload_downgrade_reason_name(PreloadDowngradeReason reason) noexcept {
    switch (reason) {
    case PreloadDowngradeReason::Hidden:
        return "hidden";
    case PreloadDowngradeReason::ResourcesShort:
        return "resources_short";
    case PreloadDowngradeReason::DecoderLimit:
        return "decoder_limit";
    }
    return "unknown";
}

struct MediaSource {
    std::string src;
    std::string type;

    [[nodiscard]] friend bool operator==(const MediaSource&, const MediaSource&) = default;
};

struct QualityVariant {
    std::string id;
    int width = 0;
    int height = 0;
    std::uint64_t bitrate = 0;

    [[nodiscard]] friend bool operator==(const QualityVariant&, const QualityVariant&) = default;
};

struct AudioRendition {
    std::string id;
    std::string language;
    std::string label;

    [[nodiscard]] friend bool operator==(const AudioRendition&, const AudioRendition&) = default;
};

struct MediaInfo {
    // Infinite for a live source (`is_live` true).
    double duration = 0.0;
    // Of the upright picture: a stream with a quarter turn has the two exchanged.
    int width = 0;
    int height = 0;
    bool is_live = false;
    std::vector<QualityVariant> qualities;
    std::vector<AudioRendition> audio_tracks;
    // The PCM the provider writes for this source; empty when it has no audio track.
    std::optional<hal::AudioFormat> audio;
    // Live hints; the opened stream is the truth and the provider's sample wins once open.
    double live_latency_seconds = 4.0;

    [[nodiscard]] friend bool operator==(const MediaInfo&, const MediaInfo&) = default;
};

inline constexpr double kInfiniteDuration = std::numeric_limits<double>::infinity();

// Playback rate (owner, 2026-12-22): the first release plays at 1x only, because another rate needs
// a pitch-keeping time-stretch for the audio. Asking for one keeps 1x and logs
// `TESSERA_MEDIA_RATE_UNSUPPORTED` once per player.
[[nodiscard]] constexpr bool playback_rate_supported(double rate) noexcept {
    return rate == 1.0;
}

// The `preload` state observed by tests and diagnostics: what was requested, what the governor
// allowed, and which work actually happened.
struct MediaPreloadState {
    PreloadMode requested = PreloadMode::Metadata;
    PreloadMode effective = PreloadMode::Metadata;
    bool source_opened = false;
    bool network_activity = false;
    bool metadata_fetched = false;
    bool decoder_created = false;
    bool first_frame_decoded = false;
    bool media_segment_fetched = false;
    bool poster_visible = true;
    bool prefetch_trimmed = false;
};

struct MediaPlayerState {
    bool mounted = false;
    bool opening = false; // a source is being opened; `play()` waits for it
    bool ready = false;
    bool playing = false;
    bool buffering = false;
    bool stalled = false;
    bool ended = false;
    bool error = false;
    double position = 0.0;
    double duration = 0.0;
    double buffered = 0.0;
    double seekable_start = 0.0;
    double seekable_end = 0.0;
    bool is_live = false;
    std::optional<double> live_latency;
    double rate = 1.0;
    double volume = 1.0;
    bool muted = false;
    std::string quality = "auto";
    std::string variant;
    std::string audio_track;
    bool poster_visible = true;
};

enum class MediaEventKind : std::uint8_t {
    Ready,
    PlayingChange,
    TimeUpdate,
    Buffering,
    Stalled,
    Progress,
    Seeking,
    Seeked,
    RateChange,
    QualityChange,
    AudioTrackChange,
    Ended,
    VolumeChange,
    Error,
};

// One normalized component event (docs/specs/media-components-v1.md section 4). The struct
// carries the union of the payload fields; each event kind documents the fields it fills in the
// spec table, and tests read the ones named by the kind.
struct MediaEvent {
    MediaEventKind kind = MediaEventKind::TimeUpdate;
    // Ready
    double duration = 0.0;
    int width = 0;
    int height = 0;
    bool is_live = false;
    std::vector<QualityVariant> qualities;
    std::vector<AudioRendition> audio_tracks;
    // PlayingChange / Buffering / Stalled
    bool playing = false;
    bool buffering = false;
    bool stalled = false;
    // TimeUpdate / Seeking / Seeked
    double position = 0.0;
    double buffered = 0.0;
    double seekable_start = 0.0;
    double seekable_end = 0.0;
    std::optional<double> live_latency;
    // RateChange
    double rate = 1.0;
    // QualityChange / AudioTrackChange
    std::string quality;
    std::string variant;
    std::string audio_track;
    // VolumeChange
    double volume = 1.0;
    bool muted = false;
    // Error
    MediaError error;
};

struct MediaMenuItem {
    std::string id;
    std::string label;
    bool selected = false;
};

} // namespace tessera::ui::media

// SPDX-License-Identifier: MIT
//
// The platform media provider seam (ADR-138 section 1/2; docs/specs/media-components-v1.md).
// The framework owns policy (source selection, preload, governor, chrome state, events); the
// provider owns opening a source, demux/decode, streaming segments and the live timeline. The
// fake in `media_fake.hpp` implements the same seam, so component tests run with no OS media
// stack, no hardware decoder and no network.

#pragma once

#include "tessera/ui/media/media_types.hpp"

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace tessera::ui::media {

using MediaHandle = std::uint64_t;

struct MediaOpenOutcome {
    MediaHandle handle = 0;
    MediaInfo info;
    bool metadata_fetched = false;
    bool decoder_created = false;
    bool first_frame_decoded = false;
    bool media_segment_fetched = false;
    bool network_activity = false;
    bool streaming = false;
};

// One timeline/network observation at a clock instant. `window_start`/`window_end` are the live
// window for a live source (`window_end == live_edge`) or `[0, duration]` otherwise.
struct MediaSample {
    double buffered = 0.0;
    double live_edge = 0.0;
    double window_start = 0.0;
    double window_end = 0.0;
    std::string abr_variant;
    std::string audio_track;
    bool network_stalled = false;
    bool buffering = false;
};

class MediaProvider {
public:
    MediaProvider() = default;
    MediaProvider(const MediaProvider&) = delete;
    MediaProvider& operator=(const MediaProvider&) = delete;
    virtual ~MediaProvider() = default;

    // #1301 capability query; `No` is skipped without an open.
    [[nodiscard]] virtual DecodeSupport can_decode(const MediaSource& source) const = 0;

    // Opens `source` with `mode` (`None` is never sent: the component treats it as "not opened").
    // A `Metadata` open reads the container header or manifest + init segment and never creates a
    // decoder. An `Auto` open also creates the decoder and decodes the first frame (and, for a
    // streaming source, fetches the first media segment).
    [[nodiscard]] virtual std::expected<MediaOpenOutcome, MediaError>
    open(const MediaSource& source, PreloadMode mode, double now_seconds) = 0;

    // Upgrades a `Metadata` session to decoding (play, or a governor-approved change).
    [[nodiscard]] virtual std::expected<void, MediaError> start_decoding(MediaHandle handle) = 0;

    // Reclaims the prefetch of an `Auto` session: P2 reclaimable resources (decoder reference
    // frames, first decoded frame, media segments) are released back to the `Metadata` state.
    virtual void trim_prefetch(MediaHandle handle) = 0;

    virtual void close(MediaHandle handle) = 0;
    [[nodiscard]] virtual std::expected<void, MediaError>
    select_audio_track(MediaHandle handle, std::string_view track_id) = 0;
    [[nodiscard]] virtual std::expected<void, MediaError> seek(MediaHandle handle,
                                                               double position) = 0;
    [[nodiscard]] virtual MediaSample sample(MediaHandle handle, double now_seconds) const = 0;
};

} // namespace tessera::ui::media

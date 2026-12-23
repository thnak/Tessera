// SPDX-License-Identifier: MIT
//
// The platform media provider seam (ADR-138 section 1/2; docs/specs/media-components-v1.md).
// The framework owns policy (source selection, preload, governor, chrome state, events); the
// provider owns opening a source, demux/decode, streaming segments and the live timeline. The
// fake in `media_fake.hpp` implements the same seam, so component tests run with no OS media
// stack, no hardware decoder and no network.

#pragma once

#include "tessera/ui/media/media_audio.hpp"
#include "tessera/ui/media/media_frame.hpp"
#include "tessera/ui/media/media_types.hpp"

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::media {

using MediaHandle = std::uint64_t;

struct MediaOpenOutcome {
    MediaHandle handle = 0;
    // The provider is still opening the source: only `handle` is valid, and `poll_open` delivers
    // the rest. A provider that touches a file, the network or a codec always answers this way,
    // because `open` runs on the UI thread (ADR-021).
    bool pending = false;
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
    // The session failed after it opened (a corrupt stream, a lost device). Sticky; the player
    // closes the handle and reports it once.
    std::optional<MediaError> error;
};

// Where a provider's decode thread delivers. Shared because the decode thread may still hold them
// for a moment after `close`: the player closes both first, so a late push answers `Closed`.
struct MediaOutputs {
    std::shared_ptr<VideoFrameQueue> video; // null for an `AudioPlayer`
    std::shared_ptr<AudioTrack> audio;
};

// Whether the platform and the hardware can run a provider at all (ADR-138 section 2): a missing
// optional system library or OS feature answers false with a reason for the one diagnostic.
struct MediaAvailability {
    bool available = true;
    std::string reason;
};

class MediaProvider {
public:
    MediaProvider() = default;
    MediaProvider(const MediaProvider&) = delete;
    MediaProvider& operator=(const MediaProvider&) = delete;
    virtual ~MediaProvider() = default;

    [[nodiscard]] virtual MediaAvailability availability() const {
        return {};
    }

    // Called once, before the first `open`. `wake` asks the UI thread for a tick from any thread:
    // an open finished, data arrived, the session failed. It must be cheap and may be called often.
    virtual void set_wake(std::function<void()> /*wake*/) {}

    // #1301 capability query; `No` is skipped without an open. Runs on the UI thread, so a provider
    // answers from a table it built when it was created, never by probing codecs here.
    [[nodiscard]] virtual DecodeSupport can_decode(const MediaSource& source) const = 0;

    // False while `can_decode` still answers provisionally (a provider that loads its plugin list
    // on its own thread). The registry does not remember an answer then.
    [[nodiscard]] virtual bool decode_answers_final() const {
        return true;
    }

    // Opens `source` with `mode` (`None` is never sent: the component treats it as "not opened").
    // A `Metadata` open reads the container header or manifest + init segment and never creates a
    // decoder. An `Auto` open also creates the decoder and decodes the first frame (and, for a
    // streaming source, fetches the first media segment).
    [[nodiscard]] virtual std::expected<MediaOpenOutcome, MediaError>
    open(const MediaSource& source, PreloadMode mode, double now_seconds) = 0;

    // The result of a `pending` open, once: empty while the source is still opening. On an error
    // the handle is dead; the caller does not close it.
    [[nodiscard]] virtual std::optional<std::expected<MediaOpenOutcome, MediaError>>
    poll_open(MediaHandle /*handle*/) {
        return std::nullopt;
    }

    // Where the session delivers decoded frames and samples. Called once, right after `open`
    // returned a handle and before `start_decoding`. A provider with nothing to deliver (a scripted
    // timeline) ignores it.
    virtual void attach_outputs(MediaHandle /*handle*/, const MediaOutputs& /*outputs*/) {}

    // Upgrades a `Metadata` session to decoding (play, or a governor-approved change).
    [[nodiscard]] virtual std::expected<void, MediaError> start_decoding(MediaHandle handle) = 0;

    // Reclaims the prefetch of an `Auto` session: P2 reclaimable resources (decoder reference
    // frames, first decoded frame, media segments) are released back to the `Metadata` state.
    virtual void trim_prefetch(MediaHandle handle) = 0;

    // Ends the session. Returns at once: a decode thread is told to stop, never joined here.
    virtual void close(MediaHandle handle) = 0;
    [[nodiscard]] virtual std::expected<void, MediaError>
    select_audio_track(MediaHandle handle, std::string_view track_id) = 0;
    // Starts `epoch` at `position`. The outputs already refuse the older epochs. The provider drops
    // decoded frames that end before `position` (it has to decode from the previous key frame), so
    // the first frame it pushes is the one to show. Returns before the seek is done.
    [[nodiscard]] virtual std::expected<void, MediaError> seek(MediaHandle handle, double position,
                                                               MediaEpoch epoch) = 0;
    [[nodiscard]] virtual MediaSample sample(MediaHandle handle, double now_seconds) const = 0;
};

} // namespace tessera::ui::media

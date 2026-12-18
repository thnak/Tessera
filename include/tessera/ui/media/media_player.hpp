// SPDX-License-Identifier: MIT
//
// `MediaPlayer`: the component state machine behind `Video` and `AudioPlayer`
// (docs/specs/media-components-v1.md; issue #1793). It owns:
//
//   * props and the controlled/uncontrolled pairs (`sources`/`src` shorthand, `preload`,
//     `playing`, `position`, `volume`, `muted`, `loop`, `rate`, `quality`, `audioTrack`);
//   * `preload` semantics (none / metadata without a decoder / auto with the governor downgrade
//     and its one diagnostic);
//   * streaming controls (ABR quality pin/unpin, audio-rendition selection, rate menu, live
//     window seek and return to the live edge);
//   * the events of section 4, rate-limited to at most 4 per second for time updates and progress;
//   * the chrome parts `quality-menu`, `audio-track-menu`, `rate-menu`, `live-button` and
//     `live-latency` (visibility and item state), and the seekable span;
//   * `play()`, `pause()` and `seek()` from the ref.
//
// Timing is the injected `runtime::Clock`, so a `ManualClock` plus `tick()` after each advance is
// deterministic. Events are delivered through one handler on the UI thread; the component never
// touches a decoder thread. Diagnostics go through the optional structured `diagnostics::Logger`
// (category Audio, stable code `TESSERA_MEDIA_PRELOAD_DOWNGRADED`).

#pragma once

#include "tessera/runtime/clock.hpp"
#include "tessera/ui/media/media_governor.hpp"
#include "tessera/ui/media/media_provider.hpp"
#include "tessera/ui/media/media_types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::diagnostics {
class Logger;
} // namespace tessera::diagnostics

namespace tessera::ui::media {

struct MediaPlayerConfig {
    // Stable player id used in diagnostics and governor slot accounting.
    std::string id = "media";
    // Whether the player is hidden; a hidden player's `preload="auto"` is lowered to `metadata`.
    bool hidden = false;
    // Event rate limits (docs/specs/media-components-v1.md section 4: at most 4 per second).
    double time_update_interval_seconds = 0.25;
    double progress_interval_seconds = 0.25;
    // Network without progress past this threshold fires `onStalled` (distinct from buffering).
    double stall_threshold_seconds = 1.0;
    // `live-button` reads as pressed while within this distance of the live edge.
    double live_edge_tolerance_seconds = 0.5;
};

class MediaPlayer {
public:
    using EventHandler = std::function<void(const MediaEvent&)>;

    MediaPlayer(MediaElementKind kind, MediaProvider& provider, runtime::Clock& clock,
                MediaResourceGovernor& governor, MediaPlayerConfig config = {},
                diagnostics::Logger* logger = nullptr);
    ~MediaPlayer();
    MediaPlayer(const MediaPlayer&) = delete;
    MediaPlayer& operator=(const MediaPlayer&) = delete;
    MediaPlayer(MediaPlayer&&) = delete;
    MediaPlayer& operator=(MediaPlayer&&) = delete;

    [[nodiscard]] MediaElementKind kind() const noexcept {
        return kind_;
    }
    void set_event_handler(EventHandler handler);

    // --- props / lifecycle ---------------------------------------------------------------------

    // `sources` in document order; `single_source(src)` is the `src` shorthand.
    [[nodiscard]] std::expected<void, MediaError> set_sources(std::vector<MediaSource> sources);
    [[nodiscard]] static std::vector<MediaSource> single_source(std::string src,
                                                                std::string type = {});
    [[nodiscard]] std::expected<void, MediaError> set_preload(PreloadMode mode);
    [[nodiscard]] std::expected<void, MediaError> mount();
    void unmount();

    // Controlled props and the ref methods.
    [[nodiscard]] std::expected<void, MediaError> set_playing(bool playing);
    [[nodiscard]] std::expected<void, MediaError> set_position(double position);
    [[nodiscard]] std::expected<void, MediaError> play();
    [[nodiscard]] std::expected<void, MediaError> pause();
    [[nodiscard]] std::expected<void, MediaError> seek(double position);
    // `live-button`: seeks to the live edge.
    [[nodiscard]] std::expected<void, MediaError> seek_to_live();

    [[nodiscard]] std::expected<void, MediaError> set_quality(std::string quality);
    [[nodiscard]] std::expected<void, MediaError> set_audio_track(std::optional<std::string> track);
    // Returns false when the rate is outside 0.5..2 (the previous rate is kept).
    bool set_rate(double rate);
    void set_volume(double volume);
    void set_muted(bool muted);
    void set_loop(bool loop);

    // Visibility and governor changes: lowers an active `preload="auto"` to `metadata` with one
    // diagnostic when the governor refuses (hidden, resources short, concurrent-decoder limit).
    void set_hidden(bool hidden);
    void reevaluate_governor();

    // Drives playback, live-window movement, buffering/stall detection and rate-limited events.
    void tick();

    // --- observation ---------------------------------------------------------------------------

    [[nodiscard]] const MediaPlayerState& state() const noexcept {
        return state_;
    }
    [[nodiscard]] const MediaPreloadState& preload_state() const noexcept {
        return preload_state_;
    }
    [[nodiscard]] const MediaInfo& info() const noexcept {
        return info_;
    }
    [[nodiscard]] bool mounted() const noexcept {
        return mounted_;
    }
    [[nodiscard]] MediaHandle handle() const noexcept {
        return handle_;
    }
    [[nodiscard]] const std::optional<MediaError>& last_error() const noexcept {
        return last_error_;
    }
    [[nodiscard]] bool loop() const noexcept {
        return loop_;
    }
    [[nodiscard]] bool hidden() const noexcept {
        return config_.hidden;
    }

    // --- chrome parts (docs/specs/media-components-v1.md section 8) ----------------------------

    [[nodiscard]] bool quality_menu_visible() const noexcept {
        return info_.qualities.size() > 1;
    }
    [[nodiscard]] bool audio_track_menu_visible() const noexcept {
        return info_.audio_tracks.size() > 1;
    }
    [[nodiscard]] bool live_button_visible() const noexcept {
        return state_.is_live;
    }
    [[nodiscard]] bool live_latency_visible() const noexcept {
        return state_.is_live;
    }
    [[nodiscard]] bool live_button_pressed() const noexcept;
    [[nodiscard]] std::vector<MediaMenuItem> quality_menu_items() const;
    [[nodiscard]] std::vector<MediaMenuItem> audio_track_menu_items() const;
    [[nodiscard]] static std::span<const double> rate_menu_values() noexcept;
    // The seek bar spans the live window for a live source, otherwise 0..duration.
    [[nodiscard]] double seek_bar_start() const noexcept {
        return state_.is_live ? state_.seekable_start : 0.0;
    }
    [[nodiscard]] double seek_bar_end() const noexcept {
        return state_.is_live ? state_.seekable_end : state_.duration;
    }

private:
    // Opens the first playable source with `requested` preload. `for_play` bypasses the hidden
    // downgrade (user intent to play) but still respects resources and the decoder limit.
    [[nodiscard]] std::expected<void, MediaError> open_source_sequence(PreloadMode requested,
                                                                       bool for_play);
    // Applies the governor downgrade (auto -> metadata) and its one diagnostic.
    void downgrade_to_metadata(PreloadDowngradeReason reason);
    void log_preload_downgrade(PreloadDowngradeReason reason);
    [[nodiscard]] std::optional<PreloadDowngradeReason> refused_preload_reason(bool for_play) const;
    [[nodiscard]] std::expected<void, MediaError> ensure_decoding();
    void close_source();
    void reset_for_open();
    void refresh_from_sample(const MediaSample& sample, double now);
    void update_quality_from_variant(std::string_view variant);
    void update_audio_track_from_sample(std::string_view track);
    void emit(MediaEvent event);
    void emit_ready();
    void emit_time_update(double now);
    void emit_progress(double now);
    [[nodiscard]] double now_seconds() const;

    MediaElementKind kind_;
    MediaProvider* provider_;
    runtime::Clock* clock_;
    MediaResourceGovernor* governor_;
    diagnostics::Logger* logger_;
    MediaPlayerConfig config_;
    EventHandler on_event_;

    std::vector<MediaSource> sources_;
    PreloadMode preload_ = PreloadMode::Metadata;
    MediaPreloadState preload_state_;
    MediaPlayerState state_;
    MediaInfo info_;
    MediaHandle handle_ = 0;
    bool mounted_ = false;
    bool ready_emitted_ = false;
    bool ended_emitted_ = false;
    bool error_emitted_ = false;
    bool loop_ = false;
    bool holds_decoder_slot_ = false;
    double opened_at_ = 0.0;
    double last_tick_at_ = 0.0;
    double last_progress_at_ = 0.0;
    double last_time_update_at_ = 0.0;
    double last_progress_event_at_ = 0.0;
    double last_progress_value_ = 0.0;
    double last_event_buffered_ = 0.0;
    std::string requested_quality_ = "auto";
    std::string current_variant_;
    std::optional<std::string> requested_audio_track_;
    std::string current_audio_track_;
    bool streaming_source_ = false;
    bool ever_played_ = false;
    std::optional<MediaError> last_error_;
};

} // namespace tessera::ui::media

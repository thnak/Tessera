// SPDX-License-Identifier: MIT
//
// `MediaBinding`: one `<Video>` or `<AudioPlayer>` of a component
// (docs/design/media-engine/runtime.md). The generated base owns one per element, builds it under
// the element's node, writes the props from every `apply_state()` and forwards its behavior calls.
//
// The binding owns the `MediaPlayer`, the surface and the library chrome. It plays only between
// `attach` and `detach`, with the `MediaHost` of the window; without one the element shows its
// poster and an error. Handlers run in `tick` only: never inside `apply_state()`, never inside an
// input dispatch and never on a decode thread.

#pragma once

#include "tessera/ui/behavior/behavior.hpp"
#include "tessera/ui/media/media_event_info.hpp"
#include "tessera/ui/media/media_types.hpp"

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui {
class Node;
} // namespace tessera::ui

namespace tessera::ui::media {

class MediaPlayer;

class MediaBinding final {
public:
    using Handler = void (*)(void* context, const MediaEventInfo& event);

    explicit MediaBinding(MediaElementKind kind);
    ~MediaBinding();
    MediaBinding(const MediaBinding&) = delete;
    MediaBinding& operator=(const MediaBinding&) = delete;

    // Builds the parts under `host`. A second call (a conditional branch that came back) builds
    // them again; the props and the handlers stay. The nodes may die before the binding does:
    // playback then stops until the next build.
    void build(Node& host);
    void on(MediaEventKind event, Handler handler, void* context);

    // --- props (docs/specs/media-components-v1.md section 3) -----------------------------------
    // Each is written as often as the owner likes; only a changed value does something.
    void set_sources(std::vector<MediaSource> sources);
    void set_src(std::string_view src);
    // Controlled: the prop is the truth, and the chrome only asks through `onPlayingChange`.
    void set_playing(bool playing);
    void set_default_playing(bool playing);
    // Controlled: a value the player did not report itself is a seek.
    void set_position(double position);
    void set_default_position(double position);
    void set_volume(double volume);
    void set_muted(bool muted);
    void set_loop(bool loop);
    void set_rate(double rate);
    void set_preload(std::string_view preload);
    void set_quality(std::string_view quality);
    void set_audio_track(std::string_view track);
    void set_fit(std::string_view fit);
    void set_poster(std::string_view src);
    void set_controls(bool controls);
    void set_label(std::string_view label);

    // --- behavior seam -------------------------------------------------------------------------
    void attach(const behavior::Services& services);
    void tick(double now_s);
    void detach();

    // --- ref (section 5) -----------------------------------------------------------------------
    void play();
    void pause();
    void seek(double position);

    // Null while detached.
    [[nodiscard]] MediaPlayer* player() noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::ui::media

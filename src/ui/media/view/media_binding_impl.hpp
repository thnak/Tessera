// SPDX-License-Identifier: MIT

#pragma once

#include "media_chrome.hpp"
#include "media_surface.hpp"
#include "tessera/ui/media/media_binding.hpp"
#include "tessera/ui/media/media_player.hpp"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::media {

struct MediaBinding::Impl final : MediaChromeActions {
    static constexpr std::size_t kEvents = static_cast<std::size_t>(MediaEventKind::Error) + 1;

    struct Route {
        Handler handler = nullptr;
        void* context = nullptr;
    };
    struct Props {
        std::vector<MediaSource> sources;
        std::optional<bool> playing;
        std::optional<double> position;
        bool default_playing = false;
        double default_position = 0.0;
        double volume = 1.0;
        bool muted = false;
        bool loop = false;
        double rate = 1.0;
        std::optional<PreloadMode> preload;
        std::string quality = "auto";
        std::string audio_track;
        std::string fit = "contain";
        std::string poster;
        bool controls = true;
    };

    explicit Impl(MediaElementKind element);

    void attach(const behavior::Services& host_services);
    void detach();
    void tick(double now_s);

    void create_player();
    void drop_player();
    // Asks the window for a tick as soon as it can: something changed outside one.
    void request_tick();
    void arm(double now_s);
    void on_player_event(const MediaEvent& event);
    void deliver_events();
    void deliver(const MediaEvent& event);
    // `onPlayingChange(playing)` without touching the player: what a controlled element does.
    void ask_playing(bool playing);
    void apply_playing(bool playing);
    void sync_chrome();
    void check_surface();
    // The nodes are on screen: in the scene, not parked and not hidden.
    [[nodiscard]] bool shown() const;
    // Under the root of the window. A conditional branch is built before it is ever shown; its
    // source opens, and its decoder starts, only when it joins the tree.
    [[nodiscard]] bool in_scene() const;

    // --- MediaChromeActions --------------------------------------------------------------------
    void toggle_playing() override;
    void seek_to(double position) override;
    void change_volume(double volume) override;
    void toggle_muted() override;
    void toggle_fullscreen() override;
    void retry() override;
    void go_live() override;
    void nodes_destroyed() override;

    MediaElementKind kind;
    MediaChrome chrome;
    MediaSurface surface;
    std::unique_ptr<MediaPlayer> player;
    MediaHost* media = nullptr;
    behavior::Services services;
    bool attached = false;
    Props props;
    std::array<Route, kEvents> routes{};
    // Emitted since the last tick, delivered by the next one.
    std::vector<MediaEvent> events;
    // What the application last heard or said, so a prop that repeats it is not a command.
    bool known_playing = false;
    double known_position = 0.0;
    double last_now_s = 0.0;
    bool chrome_dirty = true;
    bool picture_shown = false; // what the chrome was last told
    bool refusal_logged = false;
    bool missing_host_reported = false;
};

} // namespace tessera::ui::media

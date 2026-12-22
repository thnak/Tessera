// SPDX-License-Identifier: MIT

#include "media_binding_impl.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/ui/media/media_host.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>

namespace tessera::ui::media {

MediaBinding::MediaBinding(MediaElementKind kind)
    : impl_(std::make_unique<Impl>(kind)) {}

MediaBinding::~MediaBinding() {
    impl_->detach();
}

void MediaBinding::build(Node& host) {
    Impl& impl = *impl_;
    if (host.role_kind() == AriaRole::Generic) {
        host.set_role(AriaRole::Group); // an own `role` of the element stays
    }
    impl.chrome.build(host);
    impl.surface.set_node(impl.chrome.surface());
    impl.chrome.set_poster(impl.props.poster, impl.props.fit);
    impl.create_player();
    impl.sync_chrome();
}

void MediaBinding::on(MediaEventKind event, Handler handler, void* context) {
    impl_->routes[static_cast<std::size_t>(event)] = {handler, context};
}

void MediaBinding::attach(const behavior::Services& services) {
    impl_->attach(services);
}

void MediaBinding::tick(double now_s) {
    impl_->tick(now_s);
}

void MediaBinding::detach() {
    impl_->detach();
}

void MediaBinding::play() {
    impl_->apply_playing(true);
}

void MediaBinding::pause() {
    impl_->apply_playing(false);
}

void MediaBinding::seek(double position) {
    impl_->seek_to(position);
}

MediaPlayer* MediaBinding::player() noexcept {
    return impl_->player.get();
}

MediaBinding::Impl::Impl(MediaElementKind element)
    : kind(element),
      chrome(element, *this) {}

void MediaBinding::Impl::attach(const behavior::Services& host_services) {
    if (attached) {
        detach();
    }
    attached = true;
    services = host_services;
    media = services.media;
    create_player();
    sync_chrome();
    request_tick();
}

void MediaBinding::Impl::detach() {
    if (!attached) {
        return;
    }
    drop_player();
    if (services.deadline.request != nullptr) {
        services.deadline.request_deadline(this, std::numeric_limits<double>::infinity());
    }
    events.clear();
    media = nullptr;
    services = {};
    attached = false;
    sync_chrome();
}

void MediaBinding::Impl::create_player() {
    if (player != nullptr || media == nullptr || chrome.host() == nullptr || !in_scene()) {
        return;
    }
    MediaService& service = media->service();
    MediaPlayerConfig config;
    config.id = "media-" + std::to_string(chrome.host()->id());
    config.audio_output = service.audio();
    config.wake = [host = media] { host->request_wake(); };
    player = std::make_unique<MediaPlayer>(kind, service, media->clock(), service.governor(),
                                           std::move(config), service.logger());
    player->set_event_handler([this](const MediaEvent& event) { on_player_event(event); });
    player->set_volume(std::clamp(props.volume, 0.0, 1.0));
    player->set_muted(props.muted);
    player->set_loop(props.loop);
    (void)player->set_rate(props.rate);
    if (props.preload) {
        (void)player->set_preload(*props.preload);
    }
    if (props.quality != "auto") {
        (void)player->set_quality(props.quality);
    }
    if (!props.audio_track.empty()) {
        (void)player->set_audio_track(props.audio_track);
    }
    // The props are not news to the application.
    events.clear();
    known_position = props.position.value_or(props.default_position);
    player->set_start_position(known_position);
    (void)player->set_sources(props.sources);
    known_playing = props.playing.value_or(props.default_playing);
    if (known_playing) {
        player->start_when_ready();
    }
    if (!props.sources.empty()) {
        (void)player->mount(); // a failure is an `onError` like any other
    }
    if (kind == MediaElementKind::Video) {
        surface.set_player(player.get());
        media->add_surface(surface);
    }
    chrome_dirty = true;
}

void MediaBinding::Impl::drop_player() {
    if (media != nullptr) {
        media->remove_surface(surface);
    }
    surface.set_player(nullptr);
    player.reset();
    refusal_logged = false;
}

void MediaBinding::Impl::nodes_destroyed() {
    // Called from a node's destructor: only forget, never touch a node.
    chrome.release();
    surface.set_node(nullptr);
    drop_player();
    events.clear();
    if (services.deadline.request != nullptr) {
        services.deadline.request_deadline(this, std::numeric_limits<double>::infinity());
    }
}

bool MediaBinding::Impl::shown() const {
    const Node* node = chrome.host();
    if (node == nullptr) {
        return false;
    }
    for (; node != nullptr; node = node->parent()) {
        if (!node->rendered() || (node->parent() != nullptr && node->parent()->parked())) {
            return false;
        }
    }
    return in_scene();
}

bool MediaBinding::Impl::in_scene() const {
    const auto& root = media->config().root;
    const Node* top = chrome.host();
    while (top != nullptr && top->parent() != nullptr) {
        top = top->parent();
    }
    return !root || top == root();
}

void MediaBinding::Impl::tick(double now_s) {
    last_now_s = now_s;
    if (attached && media == nullptr && !std::exchange(missing_host_reported, true)) {
        MediaEvent event;
        event.kind = MediaEventKind::Error;
        event.error = {MediaErrorCode::UnsupportedFormat, "the window has no media host"};
        events.push_back(std::move(event));
    }
    if (player == nullptr) {
        create_player(); // the element may have come into the scene
    } else if (!in_scene()) {
        drop_player(); // unmounted: coming back starts over
        events.clear();
        chrome_dirty = true;
    }
    if (player != nullptr) {
        if (const bool hidden = !shown(); hidden != player->hidden()) {
            player->set_hidden(hidden);
        }
        player->tick();
        check_surface();
    }
    if (chrome_dirty) {
        sync_chrome();
    }
    deliver_events();
    arm(now_s);
}

void MediaBinding::Impl::check_surface() {
    if (kind != MediaElementKind::Video) {
        return;
    }
    surface.refresh(media->device());
    chrome_dirty = chrome_dirty || picture_shown != surface.has_picture();
    if (surface.refused() && !std::exchange(refusal_logged, true) &&
        media->service().logger() != nullptr) {
        (void)media->service().logger()->log(
            diagnostics::LogLevel::Warn, diagnostics::LogCategory::Gpu,
            "TESSERA_MEDIA_PICTURE_UNSUPPORTED: the device cannot sample the decoder's textures; "
            "showing the poster");
    }
}

void MediaBinding::Impl::request_tick() {
    chrome_dirty = true;
    if (attached) {
        services.deadline.request_deadline(this, last_now_s);
    }
}

void MediaBinding::Impl::arm(double now_s) {
    if (!attached) {
        return;
    }
    double at = std::numeric_limits<double>::infinity();
    if (!events.empty() || chrome_dirty) {
        at = now_s;
    } else if (player != nullptr) {
        // The player counts on the media clock; the deadline is on the host's.
        at = player->next_wake();
        if (std::isfinite(at)) {
            at = now_s + std::max(0.0, at - media->clock().now_seconds());
        }
    }
    services.deadline.request_deadline(this, at);
}

void MediaBinding::Impl::sync_chrome() {
    chrome_dirty = false;
    MediaChromeState state;
    state.controls = props.controls;
    state.picture = picture_shown = surface.has_picture();
    state.volume = props.volume;
    state.muted = props.muted;
    if (player != nullptr) {
        const MediaPlayerState& now = player->state();
        state.failed = now.error;
        state.playing = now.playing;
        state.buffering = now.buffering;
        state.muted = now.muted;
        state.volume = now.volume;
        state.live = now.is_live;
        state.at_live_edge = player->live_button_pressed();
        state.position = now.position;
        state.buffered = now.buffered;
        state.seek_start = player->seek_bar_start();
        state.seek_end = player->seek_bar_end();
        state.live_latency = now.live_latency.value_or(0.0);
        state.width = player->info().width;
        state.height = player->info().height;
    } else {
        state.failed = attached && media == nullptr;
    }
    if (media != nullptr) {
        state.can_fullscreen = static_cast<bool>(media->config().set_fullscreen);
        state.fullscreen = media->config().fullscreen && media->config().fullscreen();
    }
    static const MediaChromeStrings kDefaults;
    chrome.sync(state, media != nullptr ? media->config().strings : kDefaults);
}

} // namespace tessera::ui::media

// SPDX-License-Identifier: MIT
//
// Events and requests of `MediaBinding`: player events to the application's handlers, chrome
// presses to the player or, for a controlled prop, to the application.

#include "media_binding_impl.hpp"
#include "tessera/ui/media/media_host.hpp"

#include <algorithm>
#include <utility>

namespace tessera::ui::media {

void MediaBinding::Impl::on_player_event(const MediaEvent& event) {
    chrome_dirty = true;
    if (event.kind == MediaEventKind::PlayingChange) {
        // The application is told about a change it did not ask for, and only once.
        if (std::exchange(known_playing, event.playing) == event.playing) {
            return;
        }
    }
    if (event.kind == MediaEventKind::TimeUpdate || event.kind == MediaEventKind::Seeked) {
        known_position = event.position;
    }
    events.push_back(event);
}

void MediaBinding::Impl::deliver_events() {
    // A handler may play, seek or change a prop: what that emits belongs to the next tick.
    std::vector<MediaEvent> batch;
    batch.swap(events);
    for (const MediaEvent& event : batch) {
        deliver(event);
    }
}

void MediaBinding::Impl::deliver(const MediaEvent& event) {
    const Route route = routes[static_cast<std::size_t>(event.kind)];
    if (route.handler == nullptr) {
        return;
    }
    MediaEventInfo info;
    info.position = event.position;
    info.duration = event.duration;
    info.buffered = event.buffered;
    info.seekable_start = event.seekable_start;
    info.seekable_end = event.seekable_end;
    info.live_latency = event.live_latency.value_or(0.0);
    info.rate = event.rate;
    info.volume = event.volume;
    info.width = event.width;
    info.height = event.height;
    info.is_live = event.is_live;
    info.playing = event.playing;
    info.buffering = event.buffering;
    info.stalled = event.stalled;
    info.muted = event.muted;
    info.quality = event.quality;
    info.variant = event.variant;
    info.audio_track = event.audio_track;
    if (event.kind == MediaEventKind::Error) {
        info.code = media_error_code_name(event.error.code);
        info.message = event.error.message;
    }
    route.handler(route.context, info);
}

void MediaBinding::Impl::ask_playing(bool playing) {
    MediaEvent event;
    event.kind = MediaEventKind::PlayingChange;
    event.playing = playing;
    events.push_back(std::move(event));
    request_tick();
}

void MediaBinding::Impl::apply_playing(bool playing) {
    if (player != nullptr) {
        (void)(playing ? player->play() : player->pause());
        request_tick();
    }
}

void MediaBinding::Impl::toggle_playing() {
    if (player == nullptr) {
        return;
    }
    const bool next = !player->state().playing;
    if (props.playing) {
        ask_playing(next);
    } else {
        apply_playing(next);
    }
}

void MediaBinding::Impl::seek_to(double position) {
    if (player != nullptr) {
        (void)player->seek(position);
        request_tick();
    }
}

void MediaBinding::Impl::change_volume(double volume) {
    if (player != nullptr) {
        // Turning the volume up is asking to hear something.
        if (player->state().muted && volume > player->state().volume) {
            player->set_muted(false);
        }
        player->set_volume(std::clamp(volume, 0.0, 1.0));
        request_tick();
    }
}

void MediaBinding::Impl::toggle_muted() {
    if (player != nullptr) {
        player->set_muted(!player->state().muted);
        request_tick();
    }
}

void MediaBinding::Impl::toggle_fullscreen() {
    if (media != nullptr && media->config().set_fullscreen) {
        media->config().set_fullscreen(
            !(media->config().fullscreen && media->config().fullscreen()));
        request_tick();
    }
}

void MediaBinding::Impl::retry() {
    if (player == nullptr) {
        return;
    }
    if (props.playing && !*props.playing) {
        ask_playing(true);
    } else {
        apply_playing(true);
    }
}

void MediaBinding::Impl::go_live() {
    if (player != nullptr) {
        (void)player->seek_to_live();
        request_tick();
    }
}

} // namespace tessera::ui::media

// SPDX-License-Identifier: MIT
//
// The props of `MediaBinding` (docs/specs/media-components-v1.md section 3).

#include "media_binding_impl.hpp"
#include "tessera/ui/media/media_player.hpp"
#include "tessera/ui/paint/image_fit.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <utility>

namespace tessera::ui::media {
namespace {

std::optional<PreloadMode> preload_from(std::string_view text) {
    for (const PreloadMode mode : {PreloadMode::None, PreloadMode::Metadata, PreloadMode::Auto}) {
        if (preload_mode_name(mode) == text) {
            return mode;
        }
    }
    return std::nullopt;
}

} // namespace

void MediaBinding::set_sources(std::vector<MediaSource> sources) {
    Impl& impl = *impl_;
    if (impl.props.sources == sources) {
        return;
    }
    impl.props.sources = std::move(sources);
    if (impl.player == nullptr) {
        return;
    }
    MediaPlayer& player = *impl.player;
    // A controlled element goes on playing the new source; the pause in between is not news.
    const bool go_on = impl.props.playing.value_or(false);
    const bool was_playing = player.state().playing;
    const std::size_t reported = impl.events.size();
    impl.known_position = 0.0;
    // A failure is reported through `onError`.
    (void)player.set_sources(impl.props.sources);
    if (go_on) {
        const auto first = impl.events.begin() + static_cast<std::ptrdiff_t>(reported);
        impl.events.erase(std::remove_if(first, impl.events.end(),
                                         [](const MediaEvent& event) {
                                             return event.kind == MediaEventKind::PlayingChange;
                                         }),
                          impl.events.end());
        impl.known_playing = true;
        if (was_playing) {
            (void)player.play();
        } else {
            player.start_when_ready();
        }
    }
    if (!player.mounted() && !impl.props.sources.empty()) {
        (void)player.mount();
    }
    impl.request_tick();
}

void MediaBinding::set_src(std::string_view src) {
    const std::vector<MediaSource>& now = impl_->props.sources;
    if (src.empty()) {
        set_sources({});
    } else if (now.size() != 1 || now.front().src != src || !now.front().type.empty()) {
        set_sources({MediaSource{std::string(src), {}}});
    }
}

void MediaBinding::set_playing(bool playing) {
    Impl& impl = *impl_;
    const bool changed = impl.props.playing != playing;
    impl.props.playing = playing;
    if (changed && impl.player != nullptr) {
        impl.known_playing = playing;
        impl.apply_playing(playing);
    }
}

void MediaBinding::set_default_playing(bool playing) {
    impl_->props.default_playing = playing;
}

void MediaBinding::set_position(double position) {
    Impl& impl = *impl_;
    if (!std::isfinite(position) || impl.props.position == position) {
        return;
    }
    impl.props.position = position;
    if (impl.player != nullptr && position != impl.known_position) {
        impl.known_position = position;
        (void)impl.player->seek(position);
        impl.request_tick();
    }
}

void MediaBinding::set_default_position(double position) {
    impl_->props.default_position = position;
}

void MediaBinding::set_volume(double volume) {
    Impl& impl = *impl_;
    if (std::isfinite(volume) && impl.props.volume != volume) {
        impl.props.volume = volume;
        if (impl.player != nullptr) {
            impl.player->set_volume(std::clamp(volume, 0.0, 1.0));
        }
    }
}

void MediaBinding::set_muted(bool muted) {
    Impl& impl = *impl_;
    if (impl.props.muted != muted) {
        impl.props.muted = muted;
        if (impl.player != nullptr) {
            impl.player->set_muted(muted);
        }
    }
}

void MediaBinding::set_loop(bool loop) {
    impl_->props.loop = loop;
    if (impl_->player != nullptr) {
        impl_->player->set_loop(loop);
    }
}

void MediaBinding::set_rate(double rate) {
    if (impl_->props.rate != rate) {
        impl_->props.rate = rate;
        if (impl_->player != nullptr) {
            (void)impl_->player->set_rate(rate);
        }
    }
}

void MediaBinding::set_preload(std::string_view preload) {
    const std::optional<PreloadMode> mode = preload_from(preload);
    if (mode != impl_->props.preload) {
        impl_->props.preload = mode;
        if (impl_->player != nullptr) {
            (void)impl_->player->set_preload(mode.value_or(PreloadMode::Metadata));
            impl_->request_tick();
        }
    }
}

void MediaBinding::set_quality(std::string_view quality) {
    if (impl_->props.quality != quality) {
        impl_->props.quality = std::string(quality);
        if (impl_->player != nullptr) {
            (void)impl_->player->set_quality(impl_->props.quality);
        }
    }
}

void MediaBinding::set_audio_track(std::string_view track) {
    if (impl_->props.audio_track != track) {
        impl_->props.audio_track = std::string(track);
        if (impl_->player != nullptr) {
            (void)impl_->player->set_audio_track(track.empty() ? std::nullopt
                                                               : std::optional<std::string>(track));
        }
    }
}

void MediaBinding::set_fit(std::string_view fit) {
    Impl& impl = *impl_;
    if (impl.props.fit != fit) {
        impl.props.fit = std::string(fit);
        impl.surface.set_fit(paint::image_fit_of(fit).value_or(paint::ImageFit::Contain));
        impl.chrome.set_poster(impl.props.poster, impl.props.fit);
    }
}

void MediaBinding::set_poster(std::string_view src) {
    if (impl_->props.poster != src) {
        impl_->props.poster = std::string(src);
        impl_->chrome.set_poster(impl_->props.poster, impl_->props.fit);
    }
}

void MediaBinding::set_controls(bool controls) {
    if (impl_->props.controls != controls) {
        impl_->props.controls = controls;
        impl_->sync_chrome();
    }
}

void MediaBinding::set_label(std::string_view label) {
    if (impl_->props.label == nullptr || *impl_->props.label != label) {
        // The node borrows the text: the old one goes after the new one is in place.
        const std::unique_ptr<std::string> old =
            std::exchange(impl_->props.label, std::make_unique<std::string>(label));
        impl_->apply_label();
    }
}

void MediaBinding::Impl::apply_label() {
    if (chrome.host() != nullptr && props.label != nullptr) {
        (void)chrome.host()->set_aria(AriaKey::Label, *props.label);
    }
}

} // namespace tessera::ui::media

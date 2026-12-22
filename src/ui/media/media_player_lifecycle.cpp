// SPDX-License-Identifier: MIT

#include "tessera/ui/media/media_player.hpp"

#include <utility>

namespace tessera::ui::media {

std::expected<void, MediaError> MediaPlayer::set_sources(std::vector<MediaSource> sources) {
    sources_ = std::move(sources);
    if (!mounted_) {
        return {};
    }
    if (state_.playing) {
        (void)pause();
    }
    close_source();
    reset_for_open();
    return open_source_sequence(preload_, false);
}

std::expected<void, MediaError> MediaPlayer::set_preload(PreloadMode mode) {
    if (mode == preload_) {
        return {};
    }
    preload_ = mode;
    preload_state_.requested = mode;
    if (!mounted_ || state_.playing) {
        return {};
    }
    close_source();
    reset_for_open();
    return open_source_sequence(preload_, false);
}

std::expected<void, MediaError> MediaPlayer::mount() {
    if (mounted_) {
        return {};
    }
    mounted_ = true;
    state_.mounted = true;
    const bool start = autostart_;
    reset_for_open();
    if (start) {
        start_when_ready();
        return state_.error ? std::unexpected(*last_error_) : std::expected<void, MediaError>{};
    }
    return open_source_sequence(preload_, false);
}

void MediaPlayer::unmount() {
    if (!mounted_) {
        return;
    }
    close_source();
    mounted_ = false;
    reset_for_open();
    state_.mounted = false;
    preload_state_ = MediaPreloadState{};
    preload_state_.requested = preload_;
    preload_state_.effective = PreloadMode::None;
    state_.poster_visible = true;
}

} // namespace tessera::ui::media

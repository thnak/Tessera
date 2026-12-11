// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/timeline_player.hpp"

#include <utility>

namespace tessera::ui::animation {

TimelinePlayer::TimelinePlayer(Timeline timeline)
    : timeline_(std::move(timeline)) {}

void TimelinePlayer::play() noexcept {
    if (!visible_) {
        resume_on_visible_ = true;
        timeline_.pause();
        return;
    }
    resume_on_visible_ = false;
    timeline_.play();
}

void TimelinePlayer::pause() noexcept {
    resume_on_visible_ = false;
    timeline_.pause();
}

void TimelinePlayer::seek(double t) noexcept {
    timeline_.seek(t);
}

void TimelinePlayer::set_visible(bool visible) noexcept {
    if (visible_ == visible) {
        return;
    }
    visible_ = visible;
    if (!visible_) {
        if (timeline_.playing()) {
            resume_on_visible_ = true;
            timeline_.pause();
        }
        return;
    }
    if (resume_on_visible_) {
        resume_on_visible_ = false;
        timeline_.play();
    }
}

void TimelinePlayer::set_reduced_motion(bool enabled) noexcept {
    if (enabled) {
        resume_on_visible_ = false;
    }
    timeline_.set_reduced_motion(enabled);
}

TimelineTickResult TimelinePlayer::tick(double dt) noexcept {
    TimelineTickResult result;
    if (!visible_) {
        return result;
    }
    const bool was_playing = timeline_.playing();
    const bool still_playing = timeline_.tick(dt);
    result.keep_awake = still_playing;
    result.finished = was_playing && !still_playing;
    return result;
}

} // namespace tessera::ui::animation

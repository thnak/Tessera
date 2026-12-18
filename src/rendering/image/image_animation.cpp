// SPDX-License-Identifier: MIT

#include "tessera/rendering/image/image_animation.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace tessera::rendering::image {

ImageAnimationPlayer::ImageAnimationPlayer(FrameSequence sequence, const runtime::Clock& clock)
    : sequence_(std::move(sequence)), scheduler_(clock) {
    std::vector<std::uint32_t> durations;
    durations.reserve(sequence_.frames.size());
    for (const ImageFrame& frame : sequence_.frames) {
        durations.push_back(frame.duration_ms);
    }
    (void)scheduler_.set_timeline(durations, sequence_.loop_count);
}

ImageAnimationPlayer::~ImageAnimationPlayer() = default;

std::expected<void, runtime::FrameScheduleError> ImageAnimationPlayer::play() {
    const auto result = scheduler_.play();
    if (result.has_value()) {
        index_ = scheduler_.frame_index();
    }
    return result;
}

void ImageAnimationPlayer::pause() {
    scheduler_.pause();
}

void ImageAnimationPlayer::stop() {
    scheduler_.stop();
    index_ = 0;
}

runtime::FramePlayState ImageAnimationPlayer::state() const noexcept {
    return scheduler_.state();
}

std::uint32_t ImageAnimationPlayer::current_index() const noexcept {
    return index_;
}

const DecodedImage* ImageAnimationPlayer::current_frame() const noexcept {
    if (sequence_.frames.empty()) {
        return nullptr;
    }
    const std::size_t clamped =
        std::min<std::size_t>(index_, sequence_.frames.size() - 1U);
    return &sequence_.frames[clamped].image;
}

const FrameSequence& ImageAnimationPlayer::sequence() const noexcept {
    return sequence_;
}

bool ImageAnimationPlayer::advance() {
    const bool changed = scheduler_.advance();
    index_ = scheduler_.frame_index();
    return changed;
}

std::optional<double> ImageAnimationPlayer::next_deadline_seconds() const noexcept {
    return scheduler_.next_deadline_seconds();
}

const runtime::FrameScheduler& ImageAnimationPlayer::scheduler() const noexcept {
    return scheduler_;
}

} // namespace tessera::rendering::image

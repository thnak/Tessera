// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/image/image_decoder.hpp"
#include "tessera/runtime/frame_scheduler.hpp"

#include <cstdint>
#include <expected>
#include <optional>

namespace tessera::rendering::image {

// Plays a decoded FrameSequence through the shared runtime::FrameScheduler (no media session:
// animated images use the scheduler directly, deterministic under ManualClock). Frame durations
// and loop count come from the sequence; `current_frame()` is the displayed frame (the last frame
// is held after a finite loop count finishes). Frames are already decoded and oriented by the
// registry's metadata stages.
class ImageAnimationPlayer {
public:
    // Takes ownership of the sequence; the clock must outlive the player. An empty sequence leaves
    // the player unplayable (play() reports empty_timeline).
    ImageAnimationPlayer(FrameSequence sequence, const runtime::Clock& clock);
    ~ImageAnimationPlayer();

    ImageAnimationPlayer(const ImageAnimationPlayer&) = delete;
    ImageAnimationPlayer& operator=(const ImageAnimationPlayer&) = delete;
    ImageAnimationPlayer(ImageAnimationPlayer&&) = delete;
    ImageAnimationPlayer& operator=(ImageAnimationPlayer&&) = delete;

    [[nodiscard]] std::expected<void, runtime::FrameScheduleError> play();
    void pause();
    void stop();

    [[nodiscard]] runtime::FramePlayState state() const noexcept;
    [[nodiscard]] std::uint32_t current_index() const noexcept;
    [[nodiscard]] const DecodedImage* current_frame() const noexcept;
    [[nodiscard]] const FrameSequence& sequence() const noexcept;

    // Calls the scheduler's advance at clock.now_seconds(); true when the displayed frame index
    // changed (a finite finish holds the last frame and reports false; check
    // state()/next_deadline).
    [[nodiscard]] bool advance();

    [[nodiscard]] std::optional<double> next_deadline_seconds() const noexcept;
    [[nodiscard]] const runtime::FrameScheduler& scheduler() const noexcept;

private:
    FrameSequence sequence_;
    runtime::FrameScheduler scheduler_;
    std::uint32_t index_ = 0;
};

} // namespace tessera::rendering::image

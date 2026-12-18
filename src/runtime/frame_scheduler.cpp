// SPDX-License-Identifier: MIT

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/frame_scheduler.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::runtime {
namespace {

// Clock seconds are doubles; millisecond boundaries are exact integers, so a small tolerance only
// absorbs the seconds -> milliseconds conversion at a frame edge, not a real frame of lag.
constexpr double kBoundaryEpsilonMs = 1.0e-6;
constexpr std::uint64_t kMaxTimelineMs =
    static_cast<std::uint64_t>(FrameScheduler::kMaxFrames) * 4294967296ULL;

} // namespace

FrameScheduler::FrameScheduler(const Clock& clock) noexcept
    : clock_(clock) {}

std::expected<void, FrameScheduleError>
FrameScheduler::set_timeline(std::span<const std::uint32_t> durations_ms,
                             std::uint32_t loop_count) {
    if (durations_ms.empty()) {
        return std::unexpected(FrameScheduleError::empty_timeline);
    }
    if (durations_ms.size() > kMaxFrames) {
        return std::unexpected(FrameScheduleError::timeline_too_long);
    }
    std::vector<std::uint64_t> ends;
    ends.reserve(durations_ms.size());
    std::uint64_t total = 0;
    for (const std::uint32_t duration : durations_ms) {
        const std::uint64_t normalised =
            duration == 0U ? 1ULL : static_cast<std::uint64_t>(duration);
        if (total > kMaxTimelineMs - normalised) {
            return std::unexpected(FrameScheduleError::timeline_too_long);
        }
        total += normalised;
        ends.push_back(total);
    }
    ends_ms_ = std::move(ends);
    total_ms_ = total;
    loop_count_ = loop_count;
    state_ = FramePlayState::stopped;
    index_ = 0;
    completed_loops_ = 0;
    anchor_clock_seconds_ = 0.0;
    anchor_elapsed_ms_ = 0.0;
    current_elapsed_ms_ = 0.0;
    return {};
}

std::expected<void, FrameScheduleError> FrameScheduler::play() {
    if (ends_ms_.empty()) {
        return std::unexpected(FrameScheduleError::empty_timeline);
    }
    if (state_ == FramePlayState::playing) {
        return {};
    }
    const double now = clock_.now_seconds();
    if (state_ == FramePlayState::paused) {
        anchor_elapsed_ms_ = current_elapsed_ms_;
    } else {
        // stopped or finished: restart from the first frame
        index_ = 0;
        completed_loops_ = 0;
        current_elapsed_ms_ = 0.0;
        anchor_elapsed_ms_ = 0.0;
    }
    anchor_clock_seconds_ = now;
    state_ = FramePlayState::playing;
    return {};
}

void FrameScheduler::pause() {
    if (state_ != FramePlayState::playing) {
        return;
    }
    current_elapsed_ms_ = elapsed_ms_at(clock_.now_seconds());
    completed_loops_ = loops_for(current_elapsed_ms_);
    index_ = index_for(current_elapsed_ms_);
    state_ = FramePlayState::paused;
}

void FrameScheduler::stop() {
    state_ = FramePlayState::stopped;
    index_ = 0;
    completed_loops_ = 0;
    current_elapsed_ms_ = 0.0;
    anchor_elapsed_ms_ = 0.0;
    anchor_clock_seconds_ = 0.0;
}

FramePlayState FrameScheduler::state() const noexcept {
    return state_;
}

std::uint32_t FrameScheduler::frame_count() const noexcept {
    return static_cast<std::uint32_t>(ends_ms_.size());
}

std::uint32_t FrameScheduler::frame_index() const noexcept {
    return index_;
}

std::uint64_t FrameScheduler::completed_loops() const noexcept {
    return completed_loops_;
}

double FrameScheduler::elapsed_ms_at(double clock_seconds) const noexcept {
    const double delta_seconds = std::max(0.0, clock_seconds - anchor_clock_seconds_);
    return anchor_elapsed_ms_ + delta_seconds * 1000.0;
}

std::uint64_t FrameScheduler::loops_for(double elapsed_ms) const noexcept {
    if (total_ms_ == 0 || elapsed_ms <= 0.0) {
        return 0U;
    }
    const double loops =
        std::floor((elapsed_ms + kBoundaryEpsilonMs) / static_cast<double>(total_ms_));
    if (!(loops > 0.0)) {
        return 0U;
    }
    const auto value = static_cast<std::uint64_t>(loops);
    if (loop_count_ > 0U && value >= loop_count_) {
        return loop_count_;
    }
    return value;
}

std::uint32_t FrameScheduler::index_for(double elapsed_ms) const noexcept {
    if (ends_ms_.empty()) {
        return 0U;
    }
    std::uint64_t loops = loops_for(elapsed_ms);
    if (loop_count_ > 0U && loops >= loop_count_) {
        return static_cast<std::uint32_t>(ends_ms_.size() - 1U);
    }
    const double local = elapsed_ms - static_cast<double>(loops) * static_cast<double>(total_ms_);
    for (std::size_t item = 0; item < ends_ms_.size(); ++item) {
        if (static_cast<double>(ends_ms_[item]) > local + kBoundaryEpsilonMs) {
            return static_cast<std::uint32_t>(item);
        }
    }
    return static_cast<std::uint32_t>(ends_ms_.size() - 1U);
}

std::uint64_t FrameScheduler::boundary_ms(double elapsed_ms, std::uint32_t index,
                                          std::uint64_t loops) const noexcept {
    (void)elapsed_ms;
    const std::uint64_t loop_base = loops * total_ms_;
    const std::uint64_t end = ends_ms_[std::min<std::size_t>(index, ends_ms_.size() - 1U)];
    return loop_base + end;
}

bool FrameScheduler::advance() {
    if (ends_ms_.empty() || state_ != FramePlayState::playing) {
        return false;
    }
    const std::uint32_t previous = index_;
    current_elapsed_ms_ = elapsed_ms_at(clock_.now_seconds());
    const std::uint64_t loops = loops_for(current_elapsed_ms_);
    completed_loops_ = loops;
    if (loop_count_ > 0U && loops >= loop_count_) {
        index_ = static_cast<std::uint32_t>(ends_ms_.size() - 1U);
        state_ = FramePlayState::finished;
        return index_ != previous;
    }
    index_ = index_for(current_elapsed_ms_);
    return index_ != previous;
}

std::optional<double> FrameScheduler::next_deadline_seconds() const noexcept {
    if (ends_ms_.empty() || state_ != FramePlayState::playing) {
        return std::nullopt;
    }
    const double elapsed = elapsed_ms_at(clock_.now_seconds());
    const std::uint64_t loops = loops_for(elapsed);
    if (loop_count_ > 0U && loops >= loop_count_) {
        // The deadline that finishes playback is the end of the final loop.
        const std::uint64_t finish_ms = static_cast<std::uint64_t>(loop_count_) * total_ms_;
        return anchor_clock_seconds_ +
               (static_cast<double>(finish_ms) - anchor_elapsed_ms_) / 1000.0;
    }
    const std::uint32_t index = index_for(elapsed);
    const std::uint64_t boundary = boundary_ms(elapsed, index, loops);
    if (static_cast<double>(boundary) <= elapsed + kBoundaryEpsilonMs) {
        // A frame with a zero normalised duration cannot exist; defensive fallback to next loop.
        return anchor_clock_seconds_ +
               (static_cast<double>(boundary + total_ms_) - anchor_elapsed_ms_) / 1000.0;
    }
    return anchor_clock_seconds_ + (static_cast<double>(boundary) - anchor_elapsed_ms_) / 1000.0;
}

} // namespace tessera::runtime

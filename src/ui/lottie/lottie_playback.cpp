// SPDX-License-Identifier: MIT

#include "tessera/ui/lottie/lottie_playback.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::lottie {
namespace {

// A step of exactly one frame must not land short of it through rounding.
constexpr double kEpsilon = 1e-6;

} // namespace

void LottiePlayback::set_range(double begin, double end, double frame_rate) noexcept {
    const double length = std::max(0.0, end - begin);
    if (begin == begin_ && length == length_ && frame_rate == rate_) {
        return;
    }
    begin_ = begin;
    length_ = length;
    rate_ = frame_rate;
    elapsed_ = 0.0;
    completed_ = false;
}

void LottiePlayback::set_loop(bool loop) noexcept {
    loop_ = loop;
    if (loop && completed_) {
        completed_ = false;
        elapsed_ = 0.0;
    }
}

void LottiePlayback::set_speed(double speed) noexcept {
    speed_ = speed >= kMinSpeed && speed <= kMaxSpeed ? speed : 1.0;
}

void LottiePlayback::set_playing(bool playing) noexcept {
    if (playing && !playing_ && completed_) {
        completed_ = false;
        elapsed_ = 0.0;
    }
    playing_ = playing;
}

void LottiePlayback::set_reduced_motion(bool reduced) noexcept {
    if (reduced && !reduced_) {
        elapsed_ = 0.0;
        completed_ = false;
    }
    reduced_ = reduced;
}

bool LottiePlayback::running() const noexcept {
    return playing_ && !reduced_ && !completed_ && length_ > 0.0 && rate_ > 0.0;
}

bool LottiePlayback::advance(double seconds) noexcept {
    if (!running() || !(seconds > 0.0) || !std::isfinite(seconds)) {
        return false;
    }
    elapsed_ += seconds * rate_ * speed_;
    if (elapsed_ + kEpsilon < length_) {
        return false;
    }
    if (loop_) {
        elapsed_ = std::fmod(elapsed_, length_);
        return false;
    }
    elapsed_ = length_;
    completed_ = true;
    return true;
}

double LottiePlayback::frame() const noexcept {
    // The last frame of the range is `end - 1`: `end` is where the layers have left.
    const double last = std::max(0.0, std::ceil(length_) - 1.0);
    return begin_ + std::clamp(std::floor(elapsed_ + kEpsilon), 0.0, last);
}

double LottiePlayback::seconds_to_next_frame() const noexcept {
    if (!running()) {
        return 0.0;
    }
    const double next = std::min(std::floor(elapsed_ + kEpsilon) + 1.0, length_);
    return std::max(0.0, next - elapsed_) / (rate_ * speed_);
}

} // namespace tessera::ui::lottie

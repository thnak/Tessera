// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/timeline.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::animation {
namespace {

double clamp01(double x) noexcept {
    if (!(x > 0.0)) {
        return 0.0;
    }
    return x > 1.0 ? 1.0 : x;
}

double finite_or(double value, double fallback) noexcept {
    return std::isfinite(value) ? value : fallback;
}

} // namespace

double segment(double t, double a, double b) noexcept {
    if (!(b > a)) {
        return t >= b ? 1.0 : 0.0;
    }
    return clamp01((t - a) / (b - a));
}

double smoothstep(double q) noexcept {
    q = clamp01(q);
    return q * q * (3.0 - 2.0 * q);
}

double fade(double t, double begin, double end, double fade_in, double fade_out) noexcept {
    if (!(end > begin)) {
        return 0.0;
    }
    const double in = fade_in > 0.0 ? clamp01((t - begin) / fade_in) : 1.0;
    const double out = fade_out > 0.0 ? clamp01((end - t) / fade_out) : 1.0;
    return std::min(in, out);
}

Timeline::Timeline(double duration) noexcept
    : duration_(std::isfinite(duration) && duration > 0.0 ? duration : 0.0) {
    poster_ = duration_;
}

TrackId Timeline::add_track(const ScalarTrack& track) {
    ScalarTrack normalized = track;
    normalized.range.begin = finite_or(normalized.range.begin, 0.0);
    normalized.range.end = finite_or(normalized.range.end, normalized.range.begin);
    if (normalized.range.end < normalized.range.begin) {
        std::swap(normalized.range.begin, normalized.range.end);
    }
    normalized.from = finite_or(normalized.from, 0.0);
    normalized.to = finite_or(normalized.to, 0.0);
    tracks_.push_back(normalized);
    return static_cast<TrackId>(tracks_.size());
}

std::vector<TrackId> Timeline::stagger(std::span<const TimeRange> windows, double from, double to,
                                       const Easing& easing) {
    std::vector<TrackId> ids;
    ids.reserve(windows.size());
    for (const TimeRange& window : windows) {
        ids.push_back(add_track(ScalarTrack{window, from, to, easing}));
    }
    return ids;
}

void Timeline::play() noexcept {
    if (!loop_ && duration_ > 0.0 && time_ >= duration_) {
        time_ = 0.0;
    }
    playing_ = true;
}

void Timeline::pause() noexcept {
    playing_ = false;
}

void Timeline::seek(double t) noexcept {
    if (!std::isfinite(t)) {
        return;
    }
    time_ = std::clamp(t, 0.0, duration_);
}

void Timeline::set_loop(bool loop) noexcept {
    loop_ = loop;
}

void Timeline::set_rate(double rate) noexcept {
    if (std::isfinite(rate) && rate > 0.0) {
        rate_ = rate;
    }
}

void Timeline::set_poster(double t) noexcept {
    if (std::isfinite(t)) {
        poster_ = std::clamp(t, 0.0, duration_);
    }
}

void Timeline::set_reduced_motion(bool enabled) noexcept {
    reduced_motion_ = enabled;
    if (enabled) {
        seek(poster_);
        pause();
    }
}

bool Timeline::tick(double dt) noexcept {
    if (!playing_) {
        return false;
    }
    if (!std::isfinite(dt) || dt < 0.0) {
        return true;
    }
    time_ += dt * rate_;
    if (loop_) {
        if (duration_ > 0.0) {
            time_ = std::fmod(time_, duration_);
            if (time_ < 0.0) {
                time_ += duration_;
            }
        } else {
            time_ = 0.0;
        }
        return true;
    }
    if (time_ >= duration_) {
        time_ = duration_;
        playing_ = false;
    }
    return playing_;
}

const ScalarTrack* Timeline::track(TrackId id) const noexcept {
    if (id == kNoTrack || id > tracks_.size()) {
        return nullptr;
    }
    return &tracks_[id - 1];
}

double Timeline::sample(TrackId id) const noexcept {
    const ScalarTrack* found = track(id);
    if (found == nullptr) {
        return 0.0;
    }
    const ScalarTrack& value = *found;
    if (time_ <= value.range.begin) {
        return value.from;
    }
    if (time_ >= value.range.end) {
        return value.to;
    }
    const double q = segment(time_, value.range.begin, value.range.end);
    const double eased = static_cast<double>(ease(value.easing, static_cast<float>(q)));
    return value.from + (value.to - value.from) * eased;
}

} // namespace tessera::ui::animation

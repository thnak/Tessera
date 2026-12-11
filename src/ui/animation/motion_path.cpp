// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/motion_path.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::animation {
namespace {

using rendering::path::PathSegment;
using rendering::path::PointF;
using rendering::path::SegmentKind;

bool finite(PointF p) noexcept {
    return std::isfinite(p.x) && std::isfinite(p.y);
}

float clamp_progress(float progress) noexcept {
    if (!(progress > 0.0F)) {
        return 0.0F;
    }
    return std::isfinite(progress) ? std::min(progress, 1.0F) : 0.0F;
}

float distance(PointF a, PointF b) noexcept {
    return std::hypot(b.x - a.x, b.y - a.y);
}

} // namespace

MotionPath::MotionPath(std::span<const PathSegment> segments, MotionPathOptions options) {
    const int steps = std::clamp(options.curve_steps, 1, 64);
    PointF current{};
    PointF start{};
    bool have_current = false;
    bool have_subpath = false;

    auto append = [&](PointF p) {
        if (finite(p)) {
            subpaths_.back().push_back(p);
        }
    };

    for (const PathSegment& segment : segments) {
        switch (segment.kind) {
        case SegmentKind::move_to:
            if (!finite(segment.p0)) {
                have_current = false;
                break;
            }
            subpaths_.push_back({segment.p0});
            subpath_end_.push_back(0.0F);
            current = start = segment.p0;
            have_current = true;
            have_subpath = true;
            break;
        case SegmentKind::line_to:
            if (!have_current || !finite(segment.p0)) {
                break;
            }
            append(segment.p0);
            current = segment.p0;
            break;
        case SegmentKind::quad_to:
        case SegmentKind::cubic_to: {
            if (!have_current || !finite(segment.p0) || !finite(segment.p1)) {
                break;
            }
            if (segment.kind == SegmentKind::cubic_to && !finite(segment.p2)) {
                break;
            }
            const bool quad = segment.kind == SegmentKind::quad_to;
            for (int i = 1; i <= steps; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(steps);
                const float u = 1.0F - t;
                PointF p{};
                if (quad) {
                    p = {u * u * current.x + 2.0F * u * t * segment.p0.x + t * t * segment.p1.x,
                         u * u * current.y + 2.0F * u * t * segment.p0.y + t * t * segment.p1.y};
                } else {
                    const float a = u * u * u;
                    const float b = 3.0F * u * u * t;
                    const float c = 3.0F * u * t * t;
                    const float d = t * t * t;
                    p = {a * current.x + b * segment.p0.x + c * segment.p1.x + d * segment.p2.x,
                         a * current.y + b * segment.p0.y + c * segment.p1.y + d * segment.p2.y};
                }
                append(p);
            }
            current = quad ? segment.p1 : segment.p2;
            break;
        }
        case SegmentKind::close:
            if (have_subpath && have_current) {
                append(start);
                current = start;
            }
            break;
        }
    }

    // Drop empty sub-paths and record cumulative ends so sampling stays in one pass.
    std::vector<std::vector<PointF>> kept;
    kept.reserve(subpaths_.size());
    subpath_end_.clear();
    length_ = 0.0F;
    for (auto& subpath : subpaths_) {
        if (subpath.empty()) {
            continue;
        }
        for (std::size_t i = 1; i < subpath.size(); ++i) {
            const float step = distance(subpath[i - 1], subpath[i]);
            if (std::isfinite(step)) {
                length_ += step;
            }
        }
        subpath_end_.push_back(length_);
        kept.push_back(std::move(subpath));
    }
    subpaths_ = std::move(kept);
}

PointF MotionPath::sample_at(float request, float* angle) const noexcept {
    if (angle != nullptr) {
        *angle = 0.0F;
    }
    if (subpaths_.empty()) {
        return {};
    }
    float target = std::isfinite(request) ? request : 0.0F;
    target = std::clamp(target, 0.0F, length_);

    float before = 0.0F;
    for (std::size_t s = 0; s < subpaths_.size(); ++s) {
        const auto& subpath = subpaths_[s];
        const float sub_begin = before;
        const float sub_end = subpath_end_[s];
        if (target > sub_end && s + 1 < subpaths_.size()) {
            before = sub_end;
            continue;
        }
        float local = target - sub_begin;
        for (std::size_t i = 1; i < subpath.size(); ++i) {
            const PointF a = subpath[i - 1];
            const PointF b = subpath[i];
            const float span = distance(a, b);
            if (span > 0.0F && local <= span) {
                const float t = local / span;
                if (angle != nullptr) {
                    *angle = std::atan2(b.y - a.y, b.x - a.x);
                }
                return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
            }
            local -= span;
        }
        // At (or past) the sub-path end: the last point, with the last direction.
        if (angle != nullptr && subpath.size() >= 2) {
            const PointF a = subpath[subpath.size() - 2];
            const PointF b = subpath.back();
            if (a.x != b.x || a.y != b.y) {
                *angle = std::atan2(b.y - a.y, b.x - a.x);
            }
        }
        return subpath.back();
    }
    return subpaths_.back().back();
}

PointF MotionPath::point_at_distance(float distance) const noexcept {
    return sample_at(distance, nullptr);
}

PointF MotionPath::point_at(float progress) const noexcept {
    return sample_at(clamp_progress(progress) * length_, nullptr);
}

float MotionPath::angle_at_distance(float distance) const noexcept {
    float angle = 0.0F;
    (void)sample_at(distance, &angle);
    return angle;
}

float MotionPath::angle_at(float progress) const noexcept {
    return angle_at_distance(clamp_progress(progress) * length_);
}

float MotionPath::dash_offset_at_distance(float distance) const noexcept {
    const float shown = std::isfinite(distance) ? std::clamp(distance, 0.0F, length_) : 0.0F;
    return length_ - shown;
}

float MotionPath::dash_offset(float progress) const noexcept {
    const float p = clamp_progress(progress);
    return length_ * (1.0F - p);
}

std::vector<std::vector<PointF>> MotionPath::polyline_to(float progress) const {
    std::vector<std::vector<PointF>> out;
    if (subpaths_.empty()) {
        return out;
    }
    const float target = clamp_progress(progress) * length_;
    float before = 0.0F;
    for (std::size_t s = 0; s < subpaths_.size(); ++s) {
        const auto& subpath = subpaths_[s];
        const float sub_end = subpath_end_[s];
        if (target < before && s > 0) {
            break;
        }
        std::vector<PointF> piece{subpath.front()};
        float local = target - before;
        for (std::size_t i = 1; i < subpath.size(); ++i) {
            const float span = distance(subpath[i - 1], subpath[i]);
            if (span > 0.0F && local <= span) {
                if (local > 0.0F) {
                    const float t = local / span;
                    piece.push_back({subpath[i - 1].x + (subpath[i].x - subpath[i - 1].x) * t,
                                     subpath[i - 1].y + (subpath[i].y - subpath[i - 1].y) * t});
                }
                break;
            }
            local -= span;
            piece.push_back(subpath[i]);
        }
        out.push_back(std::move(piece));
        if (target <= sub_end) {
            break;
        }
        before = sub_end;
    }
    return out;
}

float MotionPath::progress_at(const Timeline& timeline, TrackId track,
                              MotionSpeed speed) const noexcept {
    const ScalarTrack* found = timeline.track(track);
    if (found == nullptr) {
        return 0.0F;
    }
    switch (speed.kind) {
    case MotionSpeedKind::Track: {
        const double progress = timeline.sample(track);
        return std::isfinite(progress) ? std::clamp(static_cast<float>(progress), 0.0F, 1.0F)
                                       : 0.0F;
    }
    case MotionSpeedKind::Linear: {
        const double q = segment(timeline.time(), found->range.begin, found->range.end);
        const float eased = ease(speed.easing, static_cast<float>(q));
        return std::clamp(eased, 0.0F, 1.0F);
    }
    case MotionSpeedKind::ConstantSpeed: {
        if (!(length_ > 0.0F) || !std::isfinite(speed.units_per_second) ||
            speed.units_per_second <= 0.0F) {
            return 0.0F;
        }
        const double elapsed = std::max(0.0, timeline.time() - found->range.begin);
        const double distance = elapsed * static_cast<double>(speed.units_per_second);
        const double raw = std::clamp(distance / static_cast<double>(length_), 0.0, 1.0);
        return std::clamp(ease(speed.easing, static_cast<float>(raw)), 0.0F, 1.0F);
    }
    }
    return 0.0F;
}

PointF MotionPath::point_at(const Timeline& timeline, TrackId track,
                            MotionSpeed speed) const noexcept {
    return point_at(progress_at(timeline, track, speed));
}

float MotionPath::dash_offset_at(const Timeline& timeline, TrackId track,
                                 MotionSpeed speed) const noexcept {
    return dash_offset(progress_at(timeline, track, speed));
}

std::vector<std::vector<PointF>> MotionPath::polyline_at(const Timeline& timeline, TrackId track,
                                                         MotionSpeed speed) const {
    return polyline_to(progress_at(timeline, track, speed));
}

double MotionPath::duration_for(const Timeline& timeline, TrackId track,
                                MotionSpeed speed) const noexcept {
    const ScalarTrack* found = timeline.track(track);
    if (found == nullptr) {
        return 0.0;
    }
    if (speed.kind == MotionSpeedKind::ConstantSpeed) {
        if (!(length_ > 0.0F) || !std::isfinite(speed.units_per_second) ||
            speed.units_per_second <= 0.0F) {
            return 0.0;
        }
        return static_cast<double>(length_) / static_cast<double>(speed.units_per_second);
    }
    return found->range.length();
}

PointF motion_point_at(const MotionPath& path, const Timeline& timeline, TrackId track) noexcept {
    return path.point_at(timeline, track, MotionSpeed::track());
}

float motion_dash_offset(const MotionPath& path, const Timeline& timeline, TrackId track) noexcept {
    return path.dash_offset_at(timeline, track, MotionSpeed::track());
}

PointF motion_point_at(const MotionPath& path, const Timeline& timeline, TrackId track,
                       MotionSpeed speed) noexcept {
    return path.point_at(timeline, track, speed);
}

float motion_dash_offset(const MotionPath& path, const Timeline& timeline, TrackId track,
                         MotionSpeed speed) noexcept {
    return path.dash_offset_at(timeline, track, speed);
}

} // namespace tessera::ui::animation

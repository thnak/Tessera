// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/animation/easing.hpp"
#include "tessera/ui/animation/timeline.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace tessera::ui::animation {

// How a MotionPath flattens curves. `curve_steps` chords per quad/cubic segment, clamped to
// [1, 64] when the path is built.
struct MotionPathOptions {
    int curve_steps = 32;
};

// How progress along a MotionPath is chosen from a Timeline track.
//
// - `track`: the track value is already the progress, so the track's own easing is the speed
//   profile. This is the compositional case: one Timeline track can drive a scalar, a dot and a
//   dash reveal together.
// - `linear`: time inside the track window maps linearly to arc-length progress, regardless of
//   the track easing.
// - `constant_speed`: distance is speed * elapsed time since the track window begins, so longer
//   paths take proportionally longer and the traversal lasts length / speed seconds (the window
//   end does not truncate it; the timeline duration still bounds playback).
//   `units_per_second` is in path units.
enum class MotionSpeedKind : std::uint8_t {
    Track,
    Linear,
    ConstantSpeed,
};

struct MotionSpeed {
    MotionSpeedKind kind = MotionSpeedKind::Track;
    // Path units per second for ConstantSpeed. Non-finite or non-positive values resolve to a
    // stopped sample.
    float units_per_second = 0.0F;
    // Easing applied after the linear/constant-speed mapping. Ignored for Track, where the
    // track already carries its easing. Linear is the default, so an explicit profile is a
    // choice rather than something a caller has to remember.
    Easing easing{};

    [[nodiscard]] static MotionSpeed track() noexcept {
        return MotionSpeed{MotionSpeedKind::Track, 0.0F, {}};
    }

    [[nodiscard]] static MotionSpeed linear(Easing easing = {}) noexcept {
        return MotionSpeed{MotionSpeedKind::Linear, 0.0F, easing};
    }

    [[nodiscard]] static MotionSpeed constant_speed(float units_per_second,
                                                    Easing easing = {}) noexcept {
        return MotionSpeed{MotionSpeedKind::ConstantSpeed, units_per_second, easing};
    }

    [[nodiscard]] static MotionSpeed eased(Easing easing) noexcept {
        return MotionSpeed{MotionSpeedKind::Linear, 0.0F, easing};
    }
};

// Arc-length sampling over the renderer's path model: the `getPointAtLength` half of every
// hand-written figure, without a DOM. The path is flattened once at construction (curves become
// chords, a close repeats its sub-path start), cumulative lengths are cached, and every sample
// after that is a pure function of progress or distance. Progress is clamped to [0, 1]; a
// non-finite progress samples the start. An empty or invalid path samples the origin at angle 0.
//
// Sub-paths keep their own geometry but share one progress axis: the total length is the sum of
// the sub-path lengths, and a sample past one sub-path's end continues in the next. Segments
// before the first move_to and segments touching a non-finite point are skipped.
class MotionPath {
public:
    MotionPath() = default;
    explicit MotionPath(std::span<const rendering::path::PathSegment> segments,
                        MotionPathOptions options = {});

    [[nodiscard]] bool empty() const noexcept {
        return subpaths_.empty();
    }
    [[nodiscard]] std::size_t subpath_count() const noexcept {
        return subpaths_.size();
    }
    // Total arc length in path units (0 for an empty or single-point path).
    [[nodiscard]] float length() const noexcept {
        return length_;
    }

    // The point at `distance` units along the path, clamped to its ends; the origin when empty.
    [[nodiscard]] rendering::path::PointF point_at_distance(float distance) const noexcept;
    // The point at `progress` (0..1) of the total length.
    [[nodiscard]] rendering::path::PointF point_at(float progress) const noexcept;
    // Tangent angle in radians (atan2(dy, dx)) of the segment holding the sample; 0 when the path
    // has no direction there.
    [[nodiscard]] float angle_at_distance(float distance) const noexcept;
    [[nodiscard]] float angle_at(float progress) const noexcept;

    // The stroke-dashoffset that reveals the first `progress` of the path with the dash pattern
    // [length, length]: length at progress 0, 0 at progress 1. This is the phase a dashed stroke
    // animates without re-encoding geometry.
    [[nodiscard]] float dash_offset(float progress) const noexcept;
    [[nodiscard]] float dash_offset_at_distance(float distance) const noexcept;

    // The flattened prefix up to `progress`, one polyline per sub-path it reaches, ending at the
    // interpolated sample. Progress 0 gives just the first point. Allocates; callers keep the
    // returned polylines as long as they draw them.
    [[nodiscard]] std::vector<std::vector<rendering::path::PointF>>
    polyline_to(float progress) const;

    // Point/dash samples driven by a Timeline track and an explicit speed profile. With
    // MotionSpeed::track() these are exactly motion_point_at/motion_dash_offset below.
    [[nodiscard]] rendering::path::PointF
    point_at(const Timeline& timeline, TrackId track,
             MotionSpeed speed = MotionSpeed::track()) const noexcept;
    [[nodiscard]] float dash_offset_at(const Timeline& timeline, TrackId track,
                                       MotionSpeed speed = MotionSpeed::track()) const noexcept;
    [[nodiscard]] std::vector<std::vector<rendering::path::PointF>>
    polyline_at(const Timeline& timeline, TrackId track,
                MotionSpeed speed = MotionSpeed::track()) const;
    // Seconds needed to traverse the whole path at this profile. Track/Linear are normalized to
    // the track window; ConstantSpeed is length / units_per_second.
    [[nodiscard]] double duration_for(const Timeline& timeline, TrackId track,
                                      MotionSpeed speed) const noexcept;

private:
    [[nodiscard]] float progress_at(const Timeline& timeline, TrackId track,
                                    MotionSpeed speed) const noexcept;
    [[nodiscard]] rendering::path::PointF sample_at(float distance, float* angle) const noexcept;

    std::vector<std::vector<rendering::path::PointF>> subpaths_;
    std::vector<float> subpath_end_; // cumulative length at the end of each sub-path
    float length_ = 0.0F;
};

// The point a Timeline track reaches on `path` right now: the track sample (already eased) is
// the path progress. A track that runs 0 -> 1 over its window moves a dot from the path start to
// its end, which is the whole "along" primitive figures compose.
[[nodiscard]] rendering::path::PointF
motion_point_at(const MotionPath& path, const Timeline& timeline, TrackId track) noexcept;

// The dash offset a Timeline track produces on `path` right now, for stroke reveal.
[[nodiscard]] float motion_dash_offset(const MotionPath& path, const Timeline& timeline,
                                       TrackId track) noexcept;

// Explicit-speed variants. `speed` chooses whether the track value itself is the progress
// (Track), elapsed window time is mapped linearly (Linear), or distance advances at a physical
// rate (ConstantSpeed). An easing in the profile is applied after the Linear/ConstantSpeed
// mapping; constant speed with an easing is therefore an eased traversal whose nominal rate is
// still reported by MotionPath::duration_for.
[[nodiscard]] rendering::path::PointF motion_point_at(const MotionPath& path,
                                                      const Timeline& timeline, TrackId track,
                                                      MotionSpeed speed) noexcept;
[[nodiscard]] float motion_dash_offset(const MotionPath& path, const Timeline& timeline,
                                       TrackId track, MotionSpeed speed) noexcept;

} // namespace tessera::ui::animation

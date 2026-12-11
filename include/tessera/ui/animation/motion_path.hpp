// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/path_model.hpp"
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

private:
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

} // namespace tessera::ui::animation

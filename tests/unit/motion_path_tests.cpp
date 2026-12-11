// SPDX-License-Identifier: MIT

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/motion_path.hpp"
#include "tessera/ui/animation/timeline.hpp"

#include <cmath>
#include <limits>
#include <vector>

namespace {

using tessera::rendering::path::PathSegment;
using tessera::rendering::path::PointF;
using tessera::rendering::path::SegmentKind;
using tessera::ui::animation::Easing;
using tessera::ui::animation::EasingKind;
using tessera::ui::animation::motion_dash_offset;
using tessera::ui::animation::motion_point_at;
using tessera::ui::animation::MotionPath;
using tessera::ui::animation::MotionSpeed;
using tessera::ui::animation::ScalarTrack;
using tessera::ui::animation::Timeline;
using tessera::ui::animation::TimeRange;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "motion-path: " << message << "\n";
        ++failures;
    }
    return condition;
}

bool near(float lhs, float rhs, float tolerance = 1e-4F) {
    return std::abs(lhs - rhs) <= tolerance;
}

bool near_point(PointF point, float x, float y, float tolerance = 1e-3F) {
    return near(point.x, x, tolerance) && near(point.y, y, tolerance);
}

PathSegment move(float x, float y) {
    return PathSegment{SegmentKind::move_to, {x, y}, {}, {}};
}

PathSegment line(float x, float y) {
    return PathSegment{SegmentKind::line_to, {x, y}, {}, {}};
}

PathSegment quad(PointF control, PointF end) {
    return PathSegment{SegmentKind::quad_to, control, end, {}};
}

PathSegment cubic(PointF c1, PointF c2, PointF end) {
    return PathSegment{SegmentKind::cubic_to, c1, c2, end};
}

PathSegment close() {
    return PathSegment{SegmentKind::close, {}, {}, {}};
}

void empty_and_single_point() {
    const MotionPath empty;
    expect(empty.empty(), "a default path is empty");
    expect(near(empty.length(), 0.0F), "an empty path has no length");
    expect(near_point(empty.point_at(0.5F), 0.0F, 0.0F), "an empty path samples the origin");
    expect(near(empty.angle_at(0.5F), 0.0F), "an empty path has angle 0");
    expect(near(empty.dash_offset(0.25F), 0.0F), "an empty path has dash offset 0");
    expect(empty.polyline_to(0.5F).empty(), "an empty path has no prefix");

    const std::vector<PathSegment> single{move(7.0F, 9.0F)};
    const MotionPath dot(single);
    expect(!dot.empty(), "a single point is not empty");
    expect(dot.subpath_count() == 1, "one sub-path");
    expect(near(dot.length(), 0.0F), "a single point has no length");
    expect(near_point(dot.point_at(1.0F), 7.0F, 9.0F), "a single point samples itself");
    expect(near(dot.angle_at(1.0F), 0.0F), "a single point has no direction");
}

void straight_lines() {
    const std::vector<PathSegment> segments{move(0.0F, 0.0F), line(30.0F, 0.0F),
                                            line(30.0F, 40.0F)};
    const MotionPath path(segments);
    expect(near(path.length(), 70.0F), "total length is the sum of the chords");
    expect(near_point(path.point_at(0.0F), 0.0F, 0.0F), "progress 0 is the start");
    expect(near_point(path.point_at(0.5F), 30.0F, 5.0F),
           "progress is by arc length, not vertex index");
    expect(near_point(path.point_at(1.0F), 30.0F, 40.0F), "progress 1 is the end");
    expect(near_point(path.point_at_distance(15.0F), 15.0F, 0.0F), "distance sampling");
    expect(near_point(path.point_at_distance(-5.0F), 0.0F, 0.0F), "distance clamps below");
    expect(near_point(path.point_at_distance(90.0F), 30.0F, 40.0F), "distance clamps above");
    expect(near_point(path.point_at(-1.0F), 0.0F, 0.0F), "progress clamps below");
    expect(near_point(path.point_at(2.0F), 30.0F, 40.0F), "progress clamps above");
    expect(near_point(path.point_at(std::numeric_limits<float>::quiet_NaN()), 0.0F, 0.0F),
           "a non-finite progress samples the start");

    expect(near(path.angle_at_distance(15.0F), 0.0F), "a horizontal segment points right");
    expect(near(path.angle_at_distance(50.0F), 1.57079632679F, 1e-5F),
           "a vertical segment points down");
    expect(near(path.angle_at(1.0F), 1.57079632679F, 1e-5F), "the end keeps the last direction");

    expect(near(path.dash_offset(0.0F), 70.0F), "dash offset at progress 0 hides the stroke");
    expect(near(path.dash_offset(0.5F), 35.0F), "dash offset follows the revealed share");
    expect(near(path.dash_offset(1.0F), 0.0F), "dash offset at progress 1 shows the stroke");
    expect(near(path.dash_offset_at_distance(20.0F), 50.0F), "dash offset from a distance");

    const auto prefix = path.polyline_to(0.5F);
    expect(prefix.size() == 1, "one prefix polyline");
    expect(prefix.front().size() == 3, "the prefix ends at the interpolated sample");
    expect(near_point(prefix.front().back(), 30.0F, 5.0F), "the prefix ends on the path");
    expect(path.polyline_to(0.0F).front().size() == 1, "progress 0 is just the first point");

    const auto full = path.polyline_to(1.0F);
    expect(full.front().size() == 3, "progress 1 is the whole polyline");
}

void curves() {
    // A quadratic arch; the flattened midpoint must sit on (not above) the true peak.
    const std::vector<PathSegment> quad_segments{move(0.0F, 0.0F),
                                                 quad({50.0F, 100.0F}, {100.0F, 0.0F})};
    const MotionPath arch(quad_segments);
    expect(arch.length() > 100.0F && arch.length() < 150.0F, "a curved length exceeds its chord");
    const PointF peak = arch.point_at(0.5F);
    expect(near(peak.x, 50.0F, 0.25F), "the curved midpoint is centred");
    expect(near(peak.y, 50.0F, 0.25F), "the curved midpoint reaches the true peak height");

    const std::vector<PathSegment> cubic_segments{
        move(0.0F, 0.0F), cubic({0.0F, 30.0F}, {30.0F, 30.0F}, {30.0F, 0.0F})};
    const MotionPath wave(cubic_segments);
    expect(near_point(wave.point_at(0.0F), 0.0F, 0.0F), "a cubic starts at its move point");
    expect(near_point(wave.point_at(1.0F), 30.0F, 0.0F), "a cubic ends at its endpoint");
    expect(wave.length() > 30.0F, "a cubic length exceeds its chord");
}

void closes_and_subpaths() {
    const std::vector<PathSegment> triangle{move(0.0F, 0.0F), line(30.0F, 0.0F), line(30.0F, 40.0F),
                                            close()};
    const MotionPath closed(triangle);
    expect(near(closed.length(), 120.0F), "a close adds the closing chord");
    expect(near_point(closed.point_at(1.0F), 0.0F, 0.0F), "a closed path ends at its start");

    const std::vector<PathSegment> two{move(0.0F, 0.0F), line(10.0F, 0.0F), move(20.0F, 0.0F),
                                       line(40.0F, 0.0F)};
    const MotionPath joined(two);
    expect(joined.subpath_count() == 2, "two sub-paths");
    expect(near(joined.length(), 30.0F), "the total sums both sub-paths");
    expect(near_point(joined.point_at_distance(15.0F), 25.0F, 0.0F),
           "sampling continues in the next sub-path");
    const auto prefix = joined.polyline_to(0.5F);
    expect(prefix.size() == 2, "the prefix spans both sub-paths");
    expect(near_point(prefix.back().back(), 25.0F, 0.0F), "the prefix ends in the second sub-path");
}

void invalid_segments_are_skipped() {
    const float bad = std::numeric_limits<float>::quiet_NaN();
    const std::vector<PathSegment> segments{line(50.0F, 50.0F), // before any move_to
                                            move(0.0F, 0.0F),
                                            line(bad, 0.0F), // non-finite endpoint
                                            line(10.0F, 0.0F), quad({bad, 0.0F}, {20.0F, 0.0F})};
    const MotionPath path(segments);
    expect(path.subpath_count() == 1, "only the valid sub-path remains");
    expect(near(path.length(), 10.0F), "invalid segments contribute no length");
    expect(near_point(path.point_at(1.0F), 10.0F, 0.0F), "the end is the last valid point");
}

void speed_profiles() {
    const std::vector<PathSegment> segments{move(0.0F, 0.0F), line(100.0F, 0.0F)};
    const MotionPath path(segments);
    Timeline timeline(4.0);
    // The track value itself is eased (ease-in), but Linear/ConstantSpeed profiles must ignore
    // that and use window time / physical distance instead.
    const Easing ease_in{EasingKind::CubicBezier, 0.42F, 0.0F, 1.0F, 1.0F};
    const auto track = timeline.add_track(ScalarTrack{{1.0, 3.0}, 0.0, 1.0, ease_in});

    timeline.seek(2.0); // halfway through the window; ease-in track value is below 0.5
    const auto tracked = motion_point_at(path, timeline, track);
    const auto linear = path.point_at(timeline, track, MotionSpeed::linear());
    expect(tracked.x < 49.0F, "the track profile keeps the track easing (slow start)");
    expect(near_point(linear, 50.0F, 0.0F), "the linear profile ignores the track easing");
    expect(near(path.dash_offset_at(timeline, track, MotionSpeed::linear()), 50.0F),
           "the linear dash follows the linear profile");

    const auto eased = path.point_at(timeline, track, MotionSpeed::linear(ease_in));
    expect(near_point(eased, tracked.x, tracked.y, 1e-3F),
           "an eased linear profile matches the ease-in track at the midpoint");

    // Constant speed: 25 units/s reaches the midpoint after 2s inside the window, and the whole
    // 100-unit path after 4s even though the window is only 2s long.
    timeline.seek(3.0);
    expect(
        near_point(path.point_at(timeline, track, MotionSpeed::constant_speed(25.0F)), 50.0F, 0.0F),
        "constant speed advances by units per second");
    expect(near(static_cast<float>(
                    path.duration_for(timeline, track, MotionSpeed::constant_speed(25.0F))),
                4.0F),
           "constant-speed duration is length / rate");
    expect(
        near(static_cast<float>(path.duration_for(timeline, track, MotionSpeed::linear())), 2.0F),
        "linear duration is the track window");

    timeline.seek(4.0);
    expect(
        near_point(path.point_at(timeline, track, MotionSpeed::constant_speed(25.0F)), 75.0F, 0.0F),
        "constant speed keeps travelling after the window end until the rate covers the path");
    timeline.seek(0.5);
    expect(
        near_point(path.point_at(timeline, track, MotionSpeed::constant_speed(25.0F)), 0.0F, 0.0F),
        "constant speed has not started before the window");
    timeline.seek(3.0);
    expect(
        near_point(path.point_at(timeline, track, MotionSpeed::constant_speed(0.0F)), 0.0F, 0.0F),
        "a stopped constant speed stays at the start");
    expect(path.duration_for(timeline, track, MotionSpeed::constant_speed(0.0F)) == 0.0,
           "a stopped constant speed has no duration");

    const auto prefix = path.polyline_at(timeline, track, MotionSpeed::linear());
    expect(!prefix.empty() && near_point(prefix.front().back(), 100.0F, 0.0F),
           "the linear prefix reaches the end at the window end");

    // Edge cases: a missing track still has a well-defined constant-speed duration, and an
    // overshooting easing is clamped to the path instead of extrapolating past its end.
    expect(near(static_cast<float>(
                    path.duration_for(timeline, 99, MotionSpeed::constant_speed(25.0F))),
                4.0F),
           "constant-speed duration needs no track");
    expect(path.duration_for(timeline, 99, MotionSpeed::linear()) == 0.0,
           "a missing track has no linear duration");
    const Easing overshoot{EasingKind::CubicBezier, 0.0F, 2.0F, 1.0F, 2.0F};
    timeline.seek(2.5);
    expect(near_point(path.point_at(timeline, track, MotionSpeed::linear(overshoot)), 100.0F, 0.0F),
           "an overshooting easing clamps to the path end");
}

void timeline_along() {
    const std::vector<PathSegment> segments{move(0.0F, 0.0F), line(100.0F, 0.0F)};
    const MotionPath path(segments);
    Timeline timeline(2.0);
    const auto track = timeline.add_track(ScalarTrack{{0.0, 2.0}, 0.0, 1.0, Easing{}});

    timeline.seek(0.0);
    expect(near_point(motion_point_at(path, timeline, track), 0.0F, 0.0F),
           "the dot starts at the path start");
    expect(near(motion_dash_offset(path, timeline, track), 100.0F), "the stroke starts hidden");

    timeline.seek(1.0);
    expect(near_point(motion_point_at(path, timeline, track), 50.0F, 0.0F),
           "the dot is halfway at the track midpoint");
    expect(near(motion_dash_offset(path, timeline, track), 50.0F), "half the stroke is revealed");

    timeline.seek(2.0);
    expect(near_point(motion_point_at(path, timeline, track), 100.0F, 0.0F),
           "the dot ends at the path end");
    expect(near(motion_dash_offset(path, timeline, track), 0.0F), "the stroke is fully revealed");
}

} // namespace

int main() {
    empty_and_single_point();
    straight_lines();
    curves();
    closes_and_subpaths();
    invalid_segments_are_skipped();
    speed_profiles();
    timeline_along();
    return failures == 0 ? 0 : 1;
}

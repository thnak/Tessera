// SPDX-License-Identifier: MIT
//
// Golden frames of a MotionPath-driven figure: a dot travels a bent route while its stroke is
// revealed by the dash offset. The route is sampled through Timeline tracks, so each frame is a
// pure function of the seek time and is compared bit-exactly against
// tests/golden/baseline/motion_timeline/path_*.png. Regenerate with `--update-goldens`.

#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/software/cpu_canvas.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/motion_path.hpp"
#include "tessera/ui/animation/timeline.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_MOTION_GOLDEN_DIR
#error "TESSERA_MOTION_GOLDEN_DIR must point at tests/golden/baseline/motion_timeline"
#endif

namespace {

using namespace tessera;
namespace path = rendering::path;
namespace rhi = rendering::rhi;
using ui::animation::Easing;
using ui::animation::EasingKind;
using ui::animation::motion_dash_offset;
using ui::animation::motion_point_at;
using ui::animation::MotionPath;
using ui::animation::MotionSpeed;
using ui::animation::ScalarTrack;
using ui::animation::Timeline;
using ui::animation::TrackId;

constexpr std::uint32_t kWidth = 240;
constexpr std::uint32_t kHeight = 140;
constexpr double kDuration = 3.0;
constexpr float kDotHalf = 5.0F;
constexpr float kStrokeHalf = 1.5F;

bool update_goldens = false;
int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        testing::err() << "motion-path-golden: " << message << "\n";
        ++failures;
    }
    return condition;
}

MotionPath route_path() {
    const std::vector<path::PathSegment> segments{
        {path::SegmentKind::move_to, {24.0F, 118.0F}, {}, {}},
        {path::SegmentKind::line_to, {96.0F, 118.0F}, {}, {}},
        {path::SegmentKind::quad_to, {150.0F, 118.0F}, {150.0F, 66.0F}, {}},
        {path::SegmentKind::line_to, {216.0F, 66.0F}, {}, {}},
    };
    return MotionPath(segments);
}

void draw_segment(rendering::software::CpuCanvas& canvas, path::PointF a, path::PointF b,
                  rhi::Color color, float half) {
    const float steps = std::max(1.0F, std::abs(b.x - a.x) + std::abs(b.y - a.y));
    const int count = static_cast<int>(steps);
    for (int i = 0; i <= count; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(count);
        const float x = a.x + (b.x - a.x) * t;
        const float y = a.y + (b.y - a.y) * t;
        canvas.fill_rect({x - half, y - half, half * 2.0F, half * 2.0F}, color);
    }
}

std::vector<std::uint8_t> frame(Timeline& timeline, const MotionPath& route, TrackId along,
                                double t, MotionSpeed speed = MotionSpeed::track()) {
    timeline.seek(t);
    rendering::software::CpuCanvas canvas(kWidth, kHeight);
    canvas.clear(rhi::rgba8(18, 22, 30));

    // The unrevealed route, then the revealed prefix on top of it.
    const auto full = route.polyline_to(1.0F);
    for (const auto& subpath : full) {
        for (std::size_t i = 1; i < subpath.size(); ++i) {
            draw_segment(canvas, subpath[i - 1], subpath[i], rhi::rgba8(52, 60, 78), kStrokeHalf);
        }
    }
    const auto prefix = route.polyline_at(timeline, along, speed);
    for (const auto& subpath : prefix) {
        for (std::size_t i = 1; i < subpath.size(); ++i) {
            draw_segment(canvas, subpath[i - 1], subpath[i], rhi::rgba8(56, 189, 248), kStrokeHalf);
        }
    }

    const path::PointF dot = route.point_at(timeline, along, speed);
    canvas.fill_rect({dot.x - kDotHalf, dot.y - kDotHalf, kDotHalf * 2.0F, kDotHalf * 2.0F},
                     rhi::rgba8(255, 255, 255));

    const auto pixels = canvas.pixels();
    return std::vector<std::uint8_t>(pixels.begin(), pixels.end());
}

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_MOTION_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(kWidth),
                                         static_cast<int>(kHeight), 4, pixels.data(),
                                         static_cast<int>(kWidth) * 4);
        testing::out() << "motion-path-golden: wrote " << baseline.string() << "\n";
        return expect(wrote != 0, "baseline written");
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded =
        stbi_load(baseline.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        return expect(false, ("cannot read baseline " + baseline.string()).c_str());
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    stbi_image_free(decoded);
    const auto diff = rendering::golden::compare_rgba(
        {kWidth, kHeight}, pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  (name + " matches the baseline bit-exactly").c_str());
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    const MotionPath route = route_path();
    expect(route.length() > 0.0F, "the route has length");

    Timeline timeline(kDuration);
    const TrackId along = timeline.add_track(ScalarTrack{
        {0.3, 2.7}, 0.0, 1.0, Easing{EasingKind::CubicBezier, 0.42F, 0.0F, 0.58F, 1.0F}});

    const auto early = frame(timeline, route, along, 0.75);
    expect(frame(timeline, route, along, 0.75) == early,
           "two runs at the same time produce identical bytes");
    expect(frame(timeline, route, along, 2.25) != early,
           "different times produce different frames");

    timeline.seek(0.3);
    expect(motion_dash_offset(route, timeline, along) == route.length(),
           "the stroke is hidden before the track starts");
    timeline.seek(2.7);
    expect(motion_dash_offset(route, timeline, along) == 0.0F, "the stroke is shown at the end");
    const path::PointF end = motion_point_at(route, timeline, along);
    expect(end.x == 216.0F && end.y == 66.0F, "the dot ends at the route end");

    // Speed profiles are explicit choices, not a hidden default. Compare away from the symmetric
    // midpoint (where ease-in-out and linear coincide): early on, the three dots sit at
    // different places on the route.
    const auto linear_frame = frame(timeline, route, along, 0.75, MotionSpeed::linear());
    const auto constant_frame =
        frame(timeline, route, along, 1.5, MotionSpeed::constant_speed(60.0F));
    expect(linear_frame != frame(timeline, route, along, 0.75),
           "the linear profile differs from the track-eased profile");
    expect(constant_frame != frame(timeline, route, along, 1.5, MotionSpeed::linear()),
           "constant speed differs from normalized linear time");

    const bool ok = check_golden("path_0750", frame(timeline, route, along, 0.75)) &&
                    check_golden("path_1500", frame(timeline, route, along, 1.5)) &&
                    check_golden("path_2250", frame(timeline, route, along, 2.25)) &&
                    check_golden("path_linear_0750", linear_frame) &&
                    check_golden("path_constspeed_1500", constant_frame);
    return ok && failures == 0 ? 0 : 1;
}

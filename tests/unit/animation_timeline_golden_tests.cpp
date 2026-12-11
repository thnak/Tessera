// SPDX-License-Identifier: MIT
//
// Golden frames of a small timeline-driven figure: three lanes whose bar width and opacity follow
// staggered tracks while a marker crosses each lane. The frames are deterministic function of
// time, so the test seeks to fixed instants and compares RGBA8 pixels bit-exactly against
// tests/golden/baseline/motion_timeline/*.png. Regenerate with `--update-goldens`.

#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/software/cpu_canvas.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/timeline.hpp"

#include <array>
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
namespace rhi = tessera::rendering::rhi;
using ui::animation::Easing;
using ui::animation::EasingKind;
using ui::animation::ScalarTrack;
using ui::animation::Timeline;
using ui::animation::TimeRange;
using ui::animation::TrackId;

constexpr std::uint32_t kWidth = 240;
constexpr std::uint32_t kHeight = 140;
constexpr double kDuration = 3.0;
constexpr float kLaneX = 16.0f;
constexpr float kLaneWidth = 208.0f;
constexpr float kLaneHeight = 24.0f;

bool update_goldens = false;
int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        testing::err() << "motion-timeline-golden: " << message << "\n";
        ++failures;
    }
    return condition;
}

struct Figure {
    Timeline timeline{kDuration};
    std::array<TrackId, 3> width{};
    std::array<TrackId, 3> alpha{};
    TrackId marker = 0;

    Figure() {
        const Easing eased{EasingKind::CubicBezier, 0.42f, 0.0f, 0.58f, 1.0f};
        const std::array<TimeRange, 3> windows{TimeRange{0.2, 1.2}, TimeRange{0.8, 1.8},
                                               TimeRange{1.4, 2.4}};
        for (std::size_t i = 0; i < windows.size(); ++i) {
            width[i] = timeline.add_track(ScalarTrack{windows[i], 0.0, kLaneWidth, eased});
            alpha[i] = timeline.add_track(
                ScalarTrack{TimeRange{windows[i].begin, windows[i].end + 0.4}, 0.25, 1.0, eased});
        }
        marker = timeline.add_track(ScalarTrack{{0.0, kDuration}, 0.0, kLaneWidth, Easing{}});
    }
};

rhi::Color lane_color(std::size_t lane, float alpha) {
    constexpr std::array<std::array<std::uint8_t, 3>, 3> kColors{
        {{56, 189, 248}, {163, 230, 53}, {250, 204, 21}}};
    const auto& c = kColors[lane];
    return rhi::rgba8(c[0], c[1], c[2], static_cast<std::uint8_t>(alpha * 255.0f));
}

std::vector<std::uint8_t> frame(Figure& figure, double t) {
    figure.timeline.seek(t);
    rendering::software::CpuCanvas canvas(kWidth, kHeight);
    canvas.clear(rhi::rgba8(18, 22, 30));
    for (std::size_t lane = 0; lane < 3; ++lane) {
        const float y = 22.0f + static_cast<float>(lane) * 36.0f;
        canvas.fill_rect({kLaneX, y, kLaneWidth, kLaneHeight}, rhi::rgba8(40, 46, 60));
        const auto width = static_cast<float>(figure.timeline.sample(figure.width[lane]));
        const auto alpha = static_cast<float>(figure.timeline.sample(figure.alpha[lane]));
        canvas.fill_rect({kLaneX, y, width, kLaneHeight}, lane_color(lane, alpha));
        const auto x = static_cast<float>(figure.timeline.sample(figure.marker));
        canvas.fill_rect({kLaneX + x, y + 8.0f, 8.0f, 8.0f}, rhi::rgba8(255, 255, 255));
    }
    const auto playhead = static_cast<float>(t / kDuration * kLaneWidth);
    canvas.fill_rect({kLaneX + playhead, 8.0f, 1.0f, 124.0f}, rhi::rgba8(255, 120, 60));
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
        testing::out() << "motion-timeline-golden: wrote " << baseline.string() << "\n";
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
    Figure figure;

    const auto early = frame(figure, 0.5);
    expect(frame(figure, 0.5) == early, "two runs at the same time produce identical bytes");
    expect(frame(figure, 2.5) != early, "different times produce different frames");

    figure.timeline.seek(kDuration);
    expect(figure.timeline.sample(figure.width[0]) == static_cast<double>(kLaneWidth),
           "the first lane is full at the end of the timeline");
    figure.timeline.seek(0.0);
    expect(figure.timeline.sample(figure.width[0]) == 0.0, "the first lane is empty at time 0");

    const bool ok = check_golden("frame_0500", frame(figure, 0.5)) &&
                    check_golden("frame_1500", frame(figure, 1.5)) &&
                    check_golden("frame_2500", frame(figure, 2.5));
    return ok && failures == 0 ? 0 : 1;
}

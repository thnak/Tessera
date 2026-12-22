// SPDX-License-Identifier: MIT
//
// A `Video` in a real window with `app::PlatformMedia` (issue #1303, Windows): the picture in the
// presented frame is the one the player says it shows, and playback survives an injected device
// loss, which replaces every import and the NV12 program. A hidden window; muted.

#include "playback_support.hpp"
#include "tessera/app/behavior_host.hpp"
#include "tessera/app/platform_media.hpp"
#include "tessera/app/window.hpp"
#include "tessera/ui/behavior/host_services.hpp"
#include "tessera/ui/media/media_binding.hpp"
#include "tessera/ui/media/media_player.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "test_clip.hpp"
#include "vulkan_internal.hpp"
#include "window_frame_pixels.hpp"

#include <cmath>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>

namespace {

using namespace tessera::testing::media;
namespace app = tessera::app;
namespace ui = tessera::ui;
namespace vulkan = tessera::rendering::vulkan;

constexpr std::uint32_t kWidth = 320;
constexpr std::uint32_t kHeight = 180;

// What codegen writes for `<Video src={clip} muted controls={false} />`.
class VideoComponent {
public:
    void build(ui::Node& parent, const std::string& clip) {
        auto element = std::make_unique<ui::Node>(2);
        element->set_element_kind("Video");
        element->set_class_name("tmed tmed-video");
        binding.set_src(clip);
        binding.set_muted(true);
        binding.set_controls(false);
        binding.set_preload("auto");
        binding.build(*element);
        parent.add_child(std::move(element));
    }
    void attach_behaviors(ui::InputRouter& router) {
        binding.attach(ui::behavior::make_services(router));
    }
    void refresh_behaviors() {}
    void tick_behaviors(double now) {
        binding.tick(now);
    }
    void detach_behaviors() {
        binding.detach();
    }

    ui::media::MediaBinding binding{ui::media::MediaElementKind::Video};
};

// The number the presented frame shows, from the bars of a clip that fills `width` x `height` CSS
// pixels in the window's corner. The frame may be larger: a scaled display, an oversized swapchain
// or the least size Windows gives a window.
std::uint32_t shown_number(app::WindowHost& window, std::uint32_t width, std::uint32_t height) {
    const auto frame = window.capture_frame_target();
    if (!frame) {
        return ~0U;
    }
    std::vector<std::uint8_t> green(static_cast<std::size_t>(width) * height);
    for (std::uint32_t y = 0; y < height; ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            green[static_cast<std::size_t>(y) * width + x] = tessera::testing::pixel_at(
                window, *frame, static_cast<float>(x) + 0.5F, static_cast<float>(y) + 0.5F)[1];
        }
    }
    return picture_number(green.data(), width, width, height);
}

bool shows_its_picture(app::WindowHost& window, VideoComponent& video, std::uint32_t width = kWidth,
                       std::uint32_t height = kHeight) {
    const VideoFrame* const frame = video.binding.player()->current_frame();
    return frame != nullptr && shown_number(window, width, height) ==
                                   static_cast<std::uint32_t>(std::lround(frame->pts * 30.0));
}

// A portrait clip in a window of its shape. The surface has only a width: the clip gives the
// height.
void shows_a_turned_clip(const std::filesystem::path& folder,
                         tessera::rendering::gpu::QuarterTurn turn) {
    const std::string clip =
        (folder / ("turn" + std::to_string(static_cast<int>(turn)) + ".mp4")).string();
    if (!expect(write_test_clip(clip, {.turn = turn, .seconds = 3.0, .audio = false}) ==
                    ClipResult::Written,
                "the turned clip is written")) {
        return;
    }
    const bool swapped = tessera::rendering::gpu::swaps_axes(turn);
    app::WindowOptions options;
    options.title = "Tessera turned media";
    options.width = swapped ? kHeight : kWidth;
    options.height = swapped ? kWidth : kHeight;
    options.visible = false;
    // What the test reads; by default a window keeps one only where that is the cheaper way.
    options.runtime.frame_target = tessera::FrameTargetMode::Always;
    options.font_path = TESSERA_TEST_FONT;
    const std::string width = std::to_string(options.width) + "px";
    ui::Node root(1);
    VideoComponent video;
    video.build(root, clip);
    app::WindowHost window(root,
                           ui::style::compile_stylesheet(".tmed { width: " + width +
                                                         "; position: relative; } .tmed-surface { "
                                                         "width: " +
                                                         width + "; }"),
                           options);
    app::PlatformMedia media(window);
    const auto behaviors = app::bind_behaviors(window, video, media.host());
    video.binding.play();
    const bool plays = wait_until([&] {
        (void)window.run(1);
        return video.binding.player() != nullptr && video.binding.player()->state().position >= 0.5;
    });
    if (!expect(plays, "a turned clip plays")) {
        return;
    }
    video.binding.pause();
    (void)window.run(2);
    const tessera::rendering::rhi::Rect& bounds = root.children().front()->bounds();
    expect(std::fabs(bounds.height - static_cast<float>(options.height)) < 1.0F,
           "the element has the upright shape");
    expect(shows_its_picture(window, video, options.width, options.height),
           "the picture is upright and fills it");
}

int run() {
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "tessera_media_window";
    std::filesystem::create_directories(folder);
    const std::string clip = (folder / "clip.mp4").string();
    if (write_test_clip(clip, {.seconds = 6.0}) != ClipResult::Written) {
        tessera::testing::out() << "media_window: skipped (no Media Foundation codecs)\n";
        return 0;
    }

    ui::Node root(1);
    VideoComponent video;
    video.build(root, clip);
    app::WindowOptions options;
    options.title = "Tessera media window";
    options.width = kWidth;
    options.height = kHeight;
    options.visible = false;
    // What the test reads; by default a window keeps one only where that is the cheaper way.
    options.runtime.frame_target = tessera::FrameTargetMode::Always;
    options.font_path = TESSERA_TEST_FONT;
    app::WindowHost window(
        root,
        ui::style::compile_stylesheet(".tmed { width: 320px; height: 180px; position: relative; }"
                                      ".tmed-surface { width: 320px; height: 180px; }"),
        options);
    auto* const device =
        window.available() ? dynamic_cast<vulkan::VulkanDevice*>(window.device()) : nullptr;
    if (device == nullptr || !device->external_texture_caps().nv12_sampling) {
        tessera::testing::out() << "media_window: skipped (no window with NV12 interop)\n";
        return 0;
    }
    app::PlatformMedia media(window);
    const auto behaviors = app::bind_behaviors(window, video, media.host());
    const auto play_on = [&](double seconds) {
        return wait_until(
            [&] {
                (void)window.run(1);
                const MediaPlayer* const player = video.binding.player();
                return player != nullptr && player->state().position >= seconds;
            },
            10.0);
    };

    video.binding.play();
    if (!expect(play_on(0.5), "it plays in the window")) {
        return 1;
    }
    expect(shows_its_picture(window, video), "the frame shows the player's picture");

    device->inject_fault_for_testing(vulkan::InjectedDeviceFault::DeviceLostOnAcquire);
    const app::WindowFrameStats after = window.run(2);
    expect(after.recovered >= 1, "the device was lost and recovered");
    const double position = video.binding.player()->state().position;
    expect(play_on(position + 1.0), "playback goes on");
    expect(shows_its_picture(window, video), "and shows the right picture on the new device");
    expect(!video.binding.player()->last_error().has_value(), "without an error");

    video.binding.pause();
    (void)window.run(2);
    expect(!video.binding.player()->state().playing && shows_its_picture(window, video),
           "a paused player keeps its picture");
    using tessera::rendering::gpu::QuarterTurn;
    for (const QuarterTurn turn : {QuarterTurn::Cw90, QuarterTurn::Cw180, QuarterTurn::Cw270}) {
        shows_a_turned_clip(folder, turn);
    }
    if (failures == 0) {
        tessera::testing::out() << "media_window: ok (presented "
                                << video.binding.player()->video_stats().presented << ", dropped "
                                << video.binding.player()->video_stats().dropped_late << ")\n";
    }
    return failures == 0 ? 0 : 1;
}

} // namespace

int main() {
    try {
        return run();
    } catch (const std::exception& error) {
        expect(false, error.what());
        return 1;
    }
}

// SPDX-License-Identifier: MIT
//
// Lavapipe golden for `interpolate-size: allow-keywords` (issue #1313): a panel with
// `height: 0` switches to `height: auto` and its 40 px of content grow it over a 200 ms linear
// transition, on a node that opts into `layout-animation: size` (the documented way a CSS layout
// property reaches layout, element-transitions-v1 section 3.7). Five fixed 50 ms ticks show the
// used content height (0, 10, 20, 30, 40 px) instead of a discrete flip. Each cell is a 160x120
// AppHost capture on a fixed clock (no wall clock, no text). Software Vulkan only; regenerate on
// lavapipe with `interpolate_size_golden_tests --update-goldens`. Registered on the lavapipe lane
// only.

#include "tessera/app/host.hpp"
#include "tessera/app/window_capture.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <array>
#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_INTERPOLATE_SIZE_GOLDEN_PATH
#error "TESSERA_INTERPOLATE_SIZE_GOLDEN_PATH must point at the committed baseline PNG"
#endif

namespace {

using tessera::ui::Node;

constexpr std::uint32_t kCellW = 160;
constexpr std::uint32_t kCellH = 120;
constexpr std::uint32_t kColumns = 5;
constexpr std::uint32_t kWidth = kCellW * kColumns;
constexpr double kStep = 0.05;

constexpr std::string_view kCss = R"(
.root { background-color: #ffffff; }
.stack { display: flex; flex-direction: column; width: 120px; height: 120px; }
.panel {
  height: 0px;
  overflow: hidden;
  background-color: #e04040;
  transition: height 200ms linear;
  interpolate-size: allow-keywords;
  layout-animation: size;
}
.panel.open { height: auto; }
.content { height: 40px; }
)";

int failures = 0;
bool update_goldens = false;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "interpolate_size_golden: " << message << "\n";
        ++failures;
    }
    return condition;
}

std::array<int, 3> sample(const tessera::app::CapturedFrame& frame, std::uint32_t x,
                          std::uint32_t y) {
    const std::size_t at = (static_cast<std::size_t>(y) * frame.width + x) * 4;
    return {frame.rgba[at], frame.rgba[at + 1], frame.rgba[at + 2]};
}

bool white(const std::array<int, 3>& pixel) {
    return pixel[0] > 245 && pixel[1] > 245 && pixel[2] > 245;
}

bool red(const std::array<int, 3>& pixel) {
    return pixel[0] > 180 && pixel[1] < 120 && pixel[2] < 120;
}

std::optional<std::vector<tessera::app::CapturedFrame>> run_row() {
    Node root(1);
    root.set_element_kind("View");
    root.set_class_name("root");
    auto stack_node = std::make_unique<Node>(2);
    stack_node->set_element_kind("View");
    stack_node->set_class_name("stack");
    Node& stack = root.add_child(std::move(stack_node));
    auto panel_node = std::make_unique<Node>(3);
    panel_node->set_element_kind("View");
    panel_node->set_class_name("panel");
    Node& panel = stack.add_child(std::move(panel_node));
    auto content_node = std::make_unique<Node>(4);
    content_node->set_element_kind("View");
    content_node->set_class_name("content");
    (void)panel.add_child(std::move(content_node));

    tessera::app::CaptureOptions options;
    options.width = kCellW;
    options.height = kCellH;
    options.font_path = TESSERA_TEST_FONT;
    std::vector<tessera::app::CapturedFrame> frames;
    const auto produced = tessera::app::capture_sequence(
        root, kCss, options, kColumns, kStep,
        [&](std::uint32_t index) {
            if (index == 0) {
                // The warm-up layout measured `height: 0`; the change starts the transition from
                // the used 0 px to the auto height (40 px of content).
                panel.set_class_name("panel open");
            }
        },
        [&](const tessera::app::CapturedFrame& frame) { frames.push_back(frame); });
    if (!produced.has_value() || frames.size() != kColumns) {
        expect(false, "all five frames captured");
        return std::nullopt;
    }
    return frames;
}

bool check_row(const std::vector<tessera::app::CapturedFrame>& frames) {
    // Column 0 is the from value (height 0), then 10/20/30 px, and column 4 the 40 px auto size.
    bool ok = true;
    ok = expect(white(sample(frames[0], 20, 5)) && white(sample(frames[0], 20, 30)),
                "frame 0 is the measured 0 px start") &&
         ok;
    ok = expect(red(sample(frames[1], 20, 5)) && white(sample(frames[1], 20, 15)),
                "frame 1 grows to 10 px") &&
         ok;
    ok = expect(red(sample(frames[2], 20, 15)) && white(sample(frames[2], 20, 25)),
                "frame 2 grows to 20 px") &&
         ok;
    ok = expect(red(sample(frames[3], 20, 25)) && white(sample(frames[3], 20, 35)),
                "frame 3 grows to 30 px") &&
         ok;
    ok = expect(red(sample(frames[4], 20, 35)) && white(sample(frames[4], 20, 50)),
                "frame 4 reaches the auto 40 px") &&
         ok;
    return ok;
}

bool build_sheet(std::vector<std::uint8_t>& sheet) {
    sheet.assign(static_cast<std::size_t>(kWidth) * kCellH * 4, 0);
    const std::optional<std::vector<tessera::app::CapturedFrame>> frames = run_row();
    if (!frames.has_value()) {
        return false;
    }
    if (!check_row(*frames)) {
        return false;
    }
    for (std::uint32_t column = 0; column < kColumns; ++column) {
        const auto& rgba = (*frames)[column].rgba;
        if (!expect(rgba.size() == static_cast<std::size_t>(kCellW) * kCellH * 4,
                    "cell has the cell extent")) {
            return false;
        }
        for (std::uint32_t y = 0; y < kCellH; ++y) {
            const auto* source = rgba.data() + static_cast<std::size_t>(y) * kCellW * 4;
            auto* target = sheet.data() + static_cast<std::size_t>(y) * kWidth * 4 +
                           static_cast<std::size_t>(column) * kCellW * 4;
            std::memcpy(target, source, kCellW * 4);
        }
    }
    return true;
}

bool compare_baseline(const std::vector<std::uint8_t>& sheet) {
    const std::filesystem::path baseline(TESSERA_INTERPOLATE_SIZE_GOLDEN_PATH);
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote =
            stbi_write_png(baseline.string().c_str(), static_cast<int>(kWidth),
                           static_cast<int>(kCellH), 4, sheet.data(), static_cast<int>(kWidth) * 4);
        if (!expect(wrote != 0, "baseline written")) {
            return false;
        }
        tessera::testing::out() << "interpolate_size_golden: wrote " << baseline.string() << "\n";
        return true;
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded =
        stbi_load(baseline.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        return expect(false, "cannot read baseline " + baseline.string() +
                                 " (regenerate with --update-goldens on lavapipe)");
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {kWidth, kCellH}, sheet,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  "the interpolate-size sheet is bit-identical to the lavapipe baseline");
}

} // namespace

int main(int argc, char** argv) {
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    try {
        std::vector<std::uint8_t> sheet;
        if (!build_sheet(sheet)) {
            return 1;
        }
        return compare_baseline(sheet) && failures == 0 ? 0 : 1;
    } catch (const std::exception& error) {
        tessera::testing::err() << "interpolate_size_golden: exception: " << error.what() << "\n";
        return 1;
    }
}

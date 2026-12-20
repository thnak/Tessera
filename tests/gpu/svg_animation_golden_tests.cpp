// SPDX-License-Identifier: MIT
//
// Lavapipe contact sheets for CSS animation of SVG presentation properties (issue #1322): one
// line-draw (`stroke-dashoffset` from 40 to 0 over a 40-unit stroke) and one path morph (an
// equal-command `d` square-to-diamond), each sampled at five fixed instants through the real
// capture path (ManualClock, 60 Hz advance, no wall clock). The frames are tiled into one PNG per
// scene, committed at tolerance 0; regenerate with `--update-goldens` on lavapipe.
//
// Software Vulkan only: a hardware device is refused with a skip.

#include "tessera/app/host.hpp"
#include "tessera/app/window_capture.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/svg_loader.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif
#ifndef TESSERA_SVG_ANIMATION_GOLDEN_DIR
#error "TESSERA_SVG_ANIMATION_GOLDEN_DIR must point at tests/golden/gpu"
#endif

namespace {

using tessera::ui::Node;

constexpr std::string_view kLineSvg =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 48 24\">"
    "<path d=\"M 4 12 L 44 12\" fill=\"none\" stroke=\"#2255cc\" stroke-width=\"4\"/>"
    "</svg>";
constexpr std::string_view kMorphSvg =
    "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 48 48\">"
    "<path d=\"M 8 8 L 40 8 L 40 40 L 8 40 Z\" fill=\"#cc5522\"/>"
    "</svg>";

constexpr std::string_view kLineCss = R"(
.capture { position: relative; background-color: #ffffff; }
.line { position: absolute; left: 8px; top: 4px; width: 48px; height: 24px;
        stroke: #2255cc; stroke-width: 4; stroke-dasharray: 40 40;
        animation: draw 1000ms linear both; }
@keyframes draw { from { stroke-dashoffset: 40 } to { stroke-dashoffset: 0 } }
)";

constexpr std::string_view kMorphCss = R"(
.capture { position: relative; background-color: #ffffff; }
.morph { position: absolute; left: 8px; top: 8px; width: 48px; height: 48px;
         animation: morph 1000ms linear both; }
@keyframes morph { from { d: M 8 8 L 40 8 L 40 40 L 8 40 Z }
                   to { d: M 24 4 L 44 24 L 24 44 L 4 24 Z } }
)";

struct Scene {
    std::string_view name;
    std::string_view css;
    std::string_view asset_name;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::string_view golden; // file name under the golden directory
};

constexpr std::array<Scene, 2> kScenes{{
    {"line-draw", kLineCss, "svg_animation/line.svg", 64, 32, "svg_animation_line_draw.png"},
    {"morph", kMorphCss, "svg_animation/morph.svg", 64, 64, "svg_animation_morph.png"},
}};

constexpr std::array<double, 5> kInstants{0.0, 0.25, 0.5, 0.75, 1.0};
constexpr std::uint32_t kMargin = 4;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "svg_animation_golden: " << message << "\n";
    }
    return condition;
}

struct Assets {
    std::string bytes;
    std::vector<tessera::ui::assets::AssetEntry> entries;
    tessera::ui::assets::AssetBundle bundle;

    Assets()
        : bytes(std::string(kLineSvg) + std::string(kMorphSvg)),
          entries{{"svg_animation/line.svg", 0, static_cast<std::uint32_t>(kLineSvg.size()),
                   "image/svg+xml"},
                  {"svg_animation/morph.svg", static_cast<std::uint32_t>(kLineSvg.size()),
                   static_cast<std::uint32_t>(kMorphSvg.size()), "image/svg+xml"}},
          bundle(entries, std::as_bytes(std::span<const char>(bytes.data(), bytes.size()))) {}
};

void build_scene(const Scene& scene, Node& root) {
    root.set_element_kind("div");
    root.set_class_name("capture");
    auto path = std::make_unique<Node>(9001);
    path->set_element_kind("Path");
    path->set_class_name(scene.asset_name == "svg_animation/line.svg" ? "line" : "morph");
    tessera::ui::PaintData data;
    data.kind = tessera::ui::PaintKind::Vector;
    data.vector_mut().asset = scene.asset_name;
    path->set_paint_data(std::move(data));
    root.add_child(std::move(path));
}

struct Sheet {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;
};

Sheet render_sheet(const Scene& scene, const Assets& assets, bool& captured) {
    captured = false;
    std::uint32_t animations_seen = 0;
    Sheet sheet;
    sheet.width = static_cast<std::uint32_t>(kInstants.size()) * (scene.width + kMargin) + kMargin;
    sheet.height = scene.height + 2 * kMargin;
    sheet.rgba.assign(static_cast<std::size_t>(sheet.width) * sheet.height * 4U, 255);
    for (std::size_t index = 0; index < kInstants.size(); ++index) {
        Node root(9000);
        build_scene(scene, root);
        tessera::app::CaptureOptions options;
        options.width = scene.width;
        options.height = scene.height;
        options.font_path = TESSERA_TEST_FONT;
        options.vector_assets = &assets.bundle;
        options.advance_seconds = kInstants[index];
        options.before_teardown = [&](tessera::app::AppHost& host) {
            animations_seen =
                std::max(animations_seen, static_cast<std::uint32_t>(host.animations().active() +
                                                                     host.animations().settled()));
        };
        const auto frame = tessera::app::capture_frame(root, scene.css, options);
        if (!frame.has_value() ||
            frame->rgba.size() != static_cast<std::size_t>(scene.width) * scene.height * 4U) {
            return sheet;
        }
        captured = true;
        const std::uint32_t x0 =
            kMargin + static_cast<std::uint32_t>(index) * (scene.width + kMargin);
        for (std::uint32_t y = 0; y < scene.height; ++y) {
            const std::uint8_t* src =
                frame->rgba.data() + static_cast<std::size_t>(y) * scene.width * 4U;
            std::uint8_t* dst =
                sheet.rgba.data() + (static_cast<std::size_t>(kMargin + y) * sheet.width + x0) * 4U;
            for (std::uint32_t x = 0; x < scene.width; ++x) {
                for (int channel = 0; channel < 3; ++channel) {
                    dst[x * 4U + static_cast<std::size_t>(channel)] = src[x * 4U + channel];
                }
                dst[x * 4U + 3U] = 255;
            }
        }
    }
    expect(animations_seen > 0, "the scene started or settled its CSS animation");
    return sheet;
}

bool compare(const Sheet& sheet, std::string_view file, bool update) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_SVG_ANIMATION_GOLDEN_DIR) / file;
    if (update) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(sheet.width),
                                         static_cast<int>(sheet.height), 4, sheet.rgba.data(),
                                         static_cast<int>(sheet.width) * 4);
        return expect(wrote != 0, "baseline written: " + baseline.string());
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
    const std::vector<std::uint8_t> expected(decoded, decoded + static_cast<std::size_t>(width) *
                                                                    height * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {sheet.width, sheet.height}, sheet.rgba,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    if (diff.mismatched != 0 || diff.size_mismatch) {
        tessera::testing::err() << "svg_animation_golden: " << file << " mismatch ("
                                << diff.mismatched << "/" << (sheet.width * sheet.height)
                                << " pixels)\n";
    }
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  std::string(file) + " is bit-identical to its lavapipe baseline");
}

// A line-draw must actually change between the ends: the first cell has no ink, the last is a
// full stroke. The morph changes silhouette area.
bool frames_differ(const Scene& scene, const Sheet& sheet) {
    const auto ink = [&](std::size_t cell, std::uint32_t x, std::uint32_t y) {
        const std::uint32_t x0 =
            kMargin + static_cast<std::uint32_t>(cell) * (scene.width + kMargin);
        const std::size_t at = (static_cast<std::size_t>(kMargin + y) * sheet.width + x0 + x) * 4U;
        return sheet.rgba[at] != 255 || sheet.rgba[at + 1] != 255 || sheet.rgba[at + 2] != 255;
    };
    if (scene.asset_name == "svg_animation/line.svg") {
        // The centre row is y = 16 in a 32px cell; the line starts at x = 8 within a 64px cell.
        bool first_ink = false;
        bool last_ink = false;
        for (std::uint32_t x = 8; x < 56; ++x) {
            first_ink = first_ink || ink(0, x, 16);
            last_ink = last_ink || ink(4, x, 16);
        }
        return expect(!first_ink, "the line-draw starts fully offset (no ink)") &&
               expect(last_ink, "the line-draw ends with the full stroke");
    }
    std::size_t first = 0;
    std::size_t last = 0;
    for (std::uint32_t y = 0; y < scene.height; ++y) {
        for (std::uint32_t x = 0; x < scene.width; ++x) {
            first += ink(0, x, y) ? 1 : 0;
            last += ink(4, x, y) ? 1 : 0;
        }
    }
    return expect(first > last + 50, "the morph's square covers more than the diamond");
}

} // namespace

int main(int argc, char** argv) {
    bool update = false;
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == "--update-goldens") {
            update = true;
        }
    }
    if (!tessera::rendering::path::svg_backend_available()) {
        tessera::testing::out() << "svg_animation_golden: skipped (ThorVG unavailable)\n";
        return 0;
    }
    std::unique_ptr<tessera::rendering::rhi::Device> probe;
    try {
        tessera::rendering::rhi::DeviceDesc desc;
        desc.backend = tessera::rendering::rhi::Backend::Vulkan;
        probe = tessera::rendering::vulkan::create_vulkan_device(desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "svg_animation_golden: skipped (no Vulkan: " << error.what()
                                << ")\n";
        return 0;
    }
    const auto info = tessera::rendering::vulkan::device_info(*probe);
    if (!info || !info->software()) {
        tessera::testing::out()
            << "svg_animation_golden: skipped (no software Vulkan device on this host)\n";
        return 0;
    }
    probe.reset();

    Assets assets;
    bool ok = true;
    for (const Scene& scene : kScenes) {
        bool captured = false;
        const Sheet sheet = render_sheet(scene, assets, captured);
        if (!captured) {
            tessera::testing::out() << "svg_animation_golden: skipped (capture unavailable)\n";
            return 0;
        }
        ok = frames_differ(scene, sheet) && ok;
        ok = compare(sheet, scene.golden, update) && ok;
    }
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "svg_animation_golden: ok\n";
    return 0;
}

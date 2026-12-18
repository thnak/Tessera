// SPDX-License-Identifier: MIT
//
// Lavapipe golden for the SVG element set (issue #1159): the TSX contact sheet compiled by
// `codegen_svg_tsx_emit` — one lowercase `<svg>` per supported basic element, plus a transformed/
// translucent group, an `<svg>` of two paints (a View of Path layers), a `<defs>`/`<use>` pair,
// linear/radial gradient fills, a `<text>` label and a stroke gradient — is built through the
// generated component and painted through the vector stack into an offscreen capture. ThorVG
// rasterizes each synthesized SVG document; Vulkan uploads and samples them on the software device,
// so the pixels are the committed lavapipe baseline at tolerance 0.
//
// Software Vulkan only: a hardware device is refused with a skip. Regenerate on lavapipe with
// `svg_elements_golden_tests --update-goldens`. The ctest entry is registered on the lavapipe lane.

#include "SvgSheet.hpp"
#include "tessera/app/window_capture.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/svg_loader.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_SVG_ELEMENTS_GOLDEN_PATH
#error "TESSERA_SVG_ELEMENTS_GOLDEN_PATH must point at the committed baseline PNG"
#endif
#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::ui::Node;

constexpr std::uint32_t kWidth = 132;
constexpr std::uint32_t kHeight = 128;

// 4 cells per row: each cell is 24x24 with a 4px margin (32px pitch); 14 cells wrap into 4 rows.
constexpr std::string_view kCss = R"(
.sheet { display: flex; flex-direction: row; flex-wrap: wrap; width: 132px; height: 128px;
         background-color: #ffffff; }
.cell { margin: 4px; }
)";

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "svg_elements_golden: " << message << "\n";
    }
    return condition;
}

// Walks the built scene: every `Path` carries a Vector payload whose asset resolves through the
// generated bundle, the `<text>` cell carries a Text payload with its SVG baseline offset, and the
// sheet holds one Path per shape run (8 single-paint cells + 2 + 2 + 3 gradient layers).
bool inspect_scene(const Node& root, const tessera::ui::assets::AssetBundle& bundle) {
    std::size_t paths = 0;
    std::size_t views = 0;
    std::size_t texts = 0;
    bool ok = true;
    const auto visit = [&](const auto& self, const Node& node) -> void {
        if (node.element_kind() == "Path") {
            ++paths;
            const auto& data = node.paint_data();
            ok = expect(data.has_value() && data->kind == tessera::ui::PaintKind::Vector,
                        "every Path carries a Vector payload") &&
                 ok;
            if (data.has_value() && data->kind == tessera::ui::PaintKind::Vector) {
                ok = expect(bundle.find(data->vector().asset).has_value(),
                            "the Path asset resolves through the generated bundle") &&
                     ok;
            }
        }
        if (node.element_kind() == "Text") {
            ++texts;
            const auto& data = node.paint_data();
            ok = expect(data.has_value() && data->kind == tessera::ui::PaintKind::Text &&
                            data->text == "A" && data->text_style().baseline_offset.has_value() &&
                            *data->text_style().baseline_offset == 0.0f,
                        "the text cell carries the baseline-offset Text payload") &&
                 ok;
        }
        if (node.element_kind() == "View") {
            ++views;
        }
        for (const auto& child : node.children()) {
            self(self, *child);
        }
    };
    visit(visit, root);
    ok = expect(paths == 15,
                "the sheet holds fifteen Path layers (grew to " + std::to_string(paths) + ")") &&
         ok;
    ok = expect(views >= 4, "the sheet has the root, multi-paint Views and the text View") && ok;
    ok = expect(texts == 1, "the sheet holds one host Text node") && ok;
    ok = expect(svg_sheet::gen::vector_assets::kAssetCount == 15,
                "the generated bundle embeds one SVG per Path layer") &&
         ok;
    return ok;
}

struct RenderResult {
    std::vector<std::uint8_t> rgba;
    bool captured = false;
    bool ok = false;
};

RenderResult render() {
    const auto bundle = svg_sheet::gen::vector_assets::bundle();
    Node root(9000);
    svg_sheet::SvgSheet component;
    component.build(root);
    RenderResult result;
    result.ok = inspect_scene(root, bundle);
    tessera::app::CaptureOptions options;
    options.width = kWidth;
    options.height = kHeight;
    options.font_path = TESSERA_TEST_FONT;
    options.vector_assets = &bundle;
    const auto frame = tessera::app::capture_frame(root, kCss, options);
    if (!frame.has_value()) {
        return result;
    }
    result.captured = true;
    result.rgba = frame->rgba;
    return result;
}

std::uint32_t pixel_at(const std::vector<std::uint8_t>& pixels, std::uint32_t x, std::uint32_t y) {
    const std::size_t index = (static_cast<std::size_t>(y) * kWidth + x) * 4;
    if (index + 3 >= pixels.size()) {
        return 0;
    }
    return (static_cast<std::uint32_t>(pixels[index]) << 24U) |
           (static_cast<std::uint32_t>(pixels[index + 1]) << 16U) |
           (static_cast<std::uint32_t>(pixels[index + 2]) << 8U) |
           static_cast<std::uint32_t>(pixels[index + 3]);
}

constexpr std::uint32_t pack(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    return (static_cast<std::uint32_t>(r) << 24U) | (static_cast<std::uint32_t>(g) << 16U) |
           (static_cast<std::uint32_t>(b) << 8U) | 0xFFU;
}

std::uint8_t channel(std::uint32_t packed, int shift) {
    return static_cast<std::uint8_t>((packed >> shift) & 0xFFU);
}

// True when any pixel of the region is non-white (ink was painted there).
bool region_has_ink(const std::vector<std::uint8_t>& pixels, std::uint32_t x0, std::uint32_t y0,
                    std::uint32_t x1, std::uint32_t y1) {
    for (std::uint32_t y = y0; y < y1; ++y) {
        for (std::uint32_t x = x0; x < x1; ++x) {
            const std::uint32_t px = pixel_at(pixels, x, y);
            if (channel(px, 24) != 255 || channel(px, 16) != 255 || channel(px, 8) != 255) {
                return true;
            }
        }
    }
    return false;
}

bool near_pixel(const std::vector<std::uint8_t>& pixels, std::uint32_t x, std::uint32_t y,
                std::uint32_t expected, int tolerance, const char* message) {
    const std::uint32_t actual = pixel_at(pixels, x, y);
    const auto channel = [](std::uint32_t packed, int shift) {
        return static_cast<int>((packed >> shift) & 0xFFU);
    };
    for (const int shift : {24, 16, 8, 0}) {
        const int delta = channel(actual, shift) - channel(expected, shift);
        if (delta < -tolerance || delta > tolerance) {
            return expect(false, std::string(message) + " at (" + std::to_string(x) + ", " +
                                     std::to_string(y) + ")");
        }
    }
    return true;
}

bool compare_baseline(const std::vector<std::uint8_t>& rgba, bool update) {
    const std::filesystem::path baseline(TESSERA_SVG_ELEMENTS_GOLDEN_PATH);
    if (update) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote =
            stbi_write_png(baseline.string().c_str(), static_cast<int>(kWidth),
                           static_cast<int>(kHeight), 4, rgba.data(), static_cast<int>(kWidth) * 4);
        if (!expect(wrote != 0, "baseline written")) {
            return false;
        }
        tessera::testing::out() << "svg_elements_golden: wrote " << baseline.string() << "\n";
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
    const std::vector<std::uint8_t> expected(decoded, decoded + static_cast<std::size_t>(width) *
                                                                    height * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {kWidth, kHeight}, rgba,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    if (diff.mismatched != 0 || diff.size_mismatch) {
        tessera::testing::err() << "svg_elements_golden: baseline mismatch (" << diff.mismatched
                                << "/" << (kWidth * kHeight) << " pixels)\n";
    }
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  "the SVG element sheet is bit-identical to the lavapipe baseline");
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
        tessera::testing::out() << "svg_elements_golden: skipped (ThorVG backend unavailable)\n";
        return 0;
    }
    // Pin only on a software Vulkan device (ADR-009); a hardware GPU skips instead of pinning.
    std::unique_ptr<tessera::rendering::rhi::Device> probe;
    try {
        tessera::rendering::rhi::DeviceDesc desc;
        desc.backend = tessera::rendering::rhi::Backend::Vulkan;
        probe = tessera::rendering::vulkan::create_vulkan_device(desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "svg_elements_golden: skipped (no Vulkan device: "
                                << error.what() << ")\n";
        return 0;
    }
    const auto info = tessera::rendering::vulkan::device_info(*probe);
    if (!info || !info->software()) {
        tessera::testing::out()
            << "svg_elements_golden: skipped (no software Vulkan device on this host)\n";
        return 0;
    }
    probe.reset();

    const RenderResult first = render();
    if (!first.captured) {
        tessera::testing::out() << "svg_elements_golden: skipped (capture unavailable)\n";
        return 0;
    }
    bool ok =
        first.ok && expect(first.rgba.size() == static_cast<std::size_t>(kWidth) * kHeight * 4,
                           "the capture has the sheet extent");
    const RenderResult second = render();
    ok = expect(second.captured && second.ok && second.rgba == first.rgba,
                "two independent captures are byte-identical") &&
         ok;
    if (!ok) {
        return 1;
    }
    const std::uint32_t white = pack(255, 255, 255);
    const std::uint32_t red = pack(224, 64, 64);
    const std::uint32_t green = pack(64, 160, 96);
    const std::uint32_t blue = pack(64, 112, 224);
    const std::uint32_t yellow = pack(224, 160, 32);
    const std::uint32_t purple = pack(192, 64, 128);
    const std::uint32_t teal = pack(32, 128, 128);
    ok = near_pixel(first.rgba, 2, 2, white, 0, "the sheet background is white") &&
         near_pixel(first.rgba, 20, 16, red, 2, "path cell fill") &&
         near_pixel(first.rgba, 48, 16, green, 2, "rect cell fill") &&
         near_pixel(first.rgba, 80, 16, blue, 2, "circle cell fill") &&
         near_pixel(first.rgba, 112, 16, yellow, 2, "ellipse cell fill") &&
         near_pixel(first.rgba, 16, 48, pack(128, 64, 192), 4, "line cell stroke") &&
         near_pixel(first.rgba, 42, 48, teal, 4, "polyline cell stroke") &&
         near_pixel(first.rgba, 80, 48, purple, 2, "polygon cell fill") &&
         near_pixel(first.rgba, 116, 49, pack(110, 110, 110), 4, "transformed translucent g") &&
         near_pixel(first.rgba, 12, 76, red, 2, "multi-paint first layer") &&
         near_pixel(first.rgba, 22, 82, blue, 2, "multi-paint second layer") &&
         near_pixel(first.rgba, 46, 78, blue, 2, "defs/use second paint") &&
         near_pixel(first.rgba, 44, 85, green, 2, "defs/use first paint") && ok;
    // Cell 11 (row 2, column 3): the linear gradient is red on its start edge and blue on its end.
    const std::uint32_t grad_left = pixel_at(first.rgba, 72, 80);
    const std::uint32_t grad_right = pixel_at(first.rgba, 86, 80);
    // Cell 12 (row 2, column 4): the radial gradient starts at the user-space centre (10, 10).
    const std::uint32_t radial_center = pixel_at(first.rgba, 110, 78);
    ok = expect(channel(grad_left, 24) > channel(grad_left, 8) + 60,
                "linear gradient fill is red on the start edge") &&
         ok;
    ok = expect(channel(grad_right, 8) > channel(grad_right, 24) + 60,
                "linear gradient fill is blue on the end edge") &&
         ok;
    ok = expect(channel(radial_center, 24) > 160 && channel(radial_center, 16) > 160 &&
                    channel(radial_center, 8) < 140,
                "radial gradient fill reaches its yellow centre") &&
         ok;
    ok = near_pixel(first.rgba, 110, 78, pack(224, 224, 64), 24,
                    "radial gradient stops start yellow") &&
         ok;
    // Cell 13 (row 3, column 1): the text baseline sits at SVG y = 16 (screen y = 100 + 16).
    ok = expect(region_has_ink(first.rgba, 8, 104, 18, 116),
                "text cell paints ink above its baseline (y = 16 -> screen 116)") &&
         ok;
    ok = expect(!region_has_ink(first.rgba, 8, 117, 18, 123),
                "text cell paints no ink below its SVG baseline") &&
         ok;
    // Cell 14 (row 3, column 2): the stroke gradient runs red to blue along the diagonal.
    const std::uint32_t stroke_red = pixel_at(first.rgba, 40, 104);
    const std::uint32_t stroke_blue = pixel_at(first.rgba, 56, 120);
    ok = expect(channel(stroke_red, 24) > channel(stroke_red, 8) + 60,
                "stroke gradient cell paints its red-side border") &&
         ok;
    ok = expect(channel(stroke_blue, 8) > channel(stroke_blue, 24) + 60,
                "stroke gradient cell paints its blue-side border") &&
         ok;
    ok = compare_baseline(first.rgba, update) && ok;
    if (!ok) {
        tessera::testing::err() << "svg_elements_golden: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "svg_elements_golden: ok\n";
    return 0;
}

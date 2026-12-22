// SPDX-License-Identifier: MIT
//
// Lavapipe golden of the `Video`/`AudioPlayer` chrome (#1301): the generated `MediaProbe` fixture,
// packages/tessera-ui/media.css and the icons codegen adds to the vector bundle, driven by the fake
// provider. Three frames below each other: paused, playing with the pointer away, and failed. The
// decoded picture itself is not part of it: the surface stays empty.
//
// Software Vulkan only. Regenerate with `media_chrome_golden_tests --update-goldens`.

#include "MediaProbe.hpp"
#include "demo_vector_assets.hpp"
#include "media_probe_driver.hpp"
#include "tessera/app/window_capture.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/svg_loader.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"

#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

namespace {

using namespace media_view_test;

constexpr std::uint32_t kWidth = 360;
constexpr std::uint32_t kHeight = 300;

// The theme tokens media.css reads, with the Instrument light values that matter here.
constexpr std::string_view kTheme = R"(
:root { --border: #d8dbe0; --border-strong: #a9afb9; --font-sans: sans-serif; --font-size-label: 13px; --line-height-label: 18px;
        --on-surface: #1a1c20; --space-1: 4px; --space-2: 8px; --space-3: 12px;
        --control-height: 32px; --radius-md: 6px; --border-width: 1px; --focus-ring: #2f6fed;
        --focus-ring-width: 2px; --focus-ring-offset: 2px; }
.root { display: flex; flex-direction: column; width: 360px; height: 300px;
        background-color: #ffffff; }
.movie { width: 360px; background-color: #35506e; }
)";

std::string read_text(const char* path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

bool append_frame(Probe& probe, std::vector<std::uint8_t>& sheet) {
    const auto bundle = demo::gen::vector_assets::bundle();
    tessera::app::CaptureOptions options;
    options.width = kWidth;
    options.height = kHeight;
    options.font_path = TESSERA_TEST_FONT;
    options.vector_assets = &bundle;
    const std::string css = std::string(kTheme) + read_text(TESSERA_MEDIA_CSS);
    const auto frame = tessera::app::capture_frame(probe.root, css, options);
    if (!frame.has_value()) {
        return false;
    }
    sheet.insert(sheet.end(), frame->rgba.begin(), frame->rgba.end());
    return true;
}

bool compare(const std::vector<std::uint8_t>& sheet, bool update) {
    constexpr const char* kPath = TESSERA_MEDIA_CHROME_GOLDEN_PATH;
    const int height = static_cast<int>(sheet.size() / 4 / kWidth);
    if (update) {
        return expect(stbi_write_png(kPath, static_cast<int>(kWidth), height, 4, sheet.data(),
                                     static_cast<int>(kWidth) * 4) != 0,
                      "the baseline is written");
    }
    int width = 0;
    int rows = 0;
    int channels = 0;
    stbi_uc* decoded = stbi_load(kPath, &width, &rows, &channels, STBI_rgb_alpha);
    if (!expect(decoded != nullptr, "the baseline reads (--update-goldens writes it)")) {
        return false;
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(rows) * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {kWidth, static_cast<std::uint32_t>(height)}, sheet,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(rows)}, expected, 0);
    return expect(diff.mismatched == 0 && !diff.size_mismatch, "the chrome matches its baseline");
}

bool software_vulkan() {
    try {
        rhi::DeviceDesc desc;
        desc.backend = rhi::Backend::Vulkan;
        const auto device = tessera::rendering::vulkan::create_vulkan_device(desc);
        const auto info = tessera::rendering::vulkan::device_info(*device);
        return info && info->software();
    } catch (const std::exception&) {
        return false;
    }
}

} // namespace

int main(int argc, char** argv) {
    const bool update = argc > 1 && std::string_view(argv[1]) == "--update-goldens";
    if (!tessera::rendering::path::svg_backend_available() || !software_vulkan()) {
        tessera::testing::out() << "media_chrome_golden: skipped (needs ThorVG and lavapipe)\n";
        return 0;
    }
    std::vector<std::uint8_t> sheet;
    Probe probe;
    bool captured = append_frame(probe, sheet);
    probe.press(Probe::labelled(probe.root, "Play"));
    probe.run(1.5);
    captured = append_frame(probe, sheet) && captured;
    probe.press(Probe::labelled(probe.root, "Break"));
    probe.run(0.2);
    captured = append_frame(probe, sheet) && captured;
    if (!captured) {
        tessera::testing::out() << "media_chrome_golden: skipped (capture unavailable)\n";
        return 0;
    }
    return compare(sheet, update) && failures == 0 ? 0 : 1;
}

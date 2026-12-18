// SPDX-License-Identifier: MIT
//
// Lavapipe golden and headless assertions for `layout-animation` (element-transitions-v1.md
// section 3.7, ADR-139 decision 1, issue #1809). A 5-column contact sheet at fixed ticks 0, 0.05,
// 0.10, 0.15 and 0.20 s (the 200 ms motion duration) for five rows:
//
//   0  removal FLIP      - the first of four items is removed; later siblings slide up
//   1  keyed reorder     - the third item moves to the front; the moved and passed items slide
//   2  size grow         - a `layout-animation: size` item grows; its sibling reflows each tick
//   3  size collapse     - a node collapses to zero height; the sibling slides up with it
//   4  low power         - `position` is kept while `size` snaps (the height is already final)
//
// Each cell is a 160x120 AppHost capture at a fixed step on a ManualClock (no wall clock, no text).
// Software Vulkan only; regenerate on lavapipe with `layout_animation_golden_tests
// --update-goldens`. The ctest entry is registered on the lavapipe lane only, like the other
// lavapipe goldens.

#include "layout_animation_golden_support.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <cstring>
#include <exception>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_LAYOUT_ANIMATION_GOLDEN_PATH
#error "TESSERA_LAYOUT_ANIMATION_GOLDEN_PATH must point at the committed baseline PNG"
#endif

namespace {

using namespace layout_animation_golden;

bool update_goldens = false;

bool build_sheet(std::vector<std::uint8_t>& sheet) {
    sheet.assign(static_cast<std::size_t>(kWidth) * kHeight * 4, 0);
    const auto rows = std::array{
        removal_row(), reorder_row(), grow_row(), collapse_row(), low_power_row(),
    };
    for (std::uint32_t row = 0; row < kRows; ++row) {
        if (!rows[row].has_value()) {
            if (capture_unavailable) {
                return false;
            }
            return expect(false, "row " + std::to_string(row) + " captured");
        }
        const auto& frames = *rows[row];
        for (std::uint32_t column = 0; column < kColumns; ++column) {
            const auto& rgba = frames[column].rgba;
            if (!expect(rgba.size() == static_cast<std::size_t>(kCellW) * kCellH * 4,
                        "row " + std::to_string(row) + " cell " + std::to_string(column) +
                            " has the cell extent")) {
                return false;
            }
            for (std::uint32_t y = 0; y < kCellH; ++y) {
                const auto* source = rgba.data() + static_cast<std::size_t>(y) * kCellW * 4;
                auto* target =
                    sheet.data() +
                    (static_cast<std::size_t>(row * kCellH + y) * kWidth + column * kCellW) * 4;
                std::memcpy(target, source, kCellW * 4);
            }
        }
    }
    const bool checks = check_removal(*rows[0]) && check_reorder(*rows[1]) &&
                        check_grow(*rows[2]) && check_collapse(*rows[3]) &&
                        check_low_power(*rows[4]);
    return checks;
}

bool compare_baseline(const std::vector<std::uint8_t>& sheet) {
    const std::filesystem::path baseline(TESSERA_LAYOUT_ANIMATION_GOLDEN_PATH);
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(kWidth),
                                         static_cast<int>(kHeight), 4, sheet.data(),
                                         static_cast<int>(kWidth) * 4);
        if (!expect(wrote != 0, "baseline written")) {
            return false;
        }
        tessera::testing::out() << "layout_animation_golden: wrote " << baseline.string() << "\n";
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
        {kWidth, kHeight}, sheet,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  "the layout-animation sheet is bit-identical to the lavapipe baseline");
}

} // namespace

int main(int argc, char** argv) {
    for (int index = 1; index < argc; ++index) {
        if (std::string_view(argv[index]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    std::vector<std::uint8_t> sheet;
    if (!build_sheet(sheet)) {
        tessera::testing::out() << "layout_animation_golden: skipped (Vulkan device unavailable)\n";
        return 0;
    }
    std::vector<std::uint8_t> again;
    if (!build_sheet(again) || !expect(sheet == again, "two independent runs are byte-identical")) {
        tessera::testing::err() << "layout_animation_golden: the sheet is not deterministic\n";
        return 1;
    }
    if (!compare_baseline(sheet) || failures != 0) {
        tessera::testing::err() << "layout_animation_golden: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "layout_animation_golden: ok\n";
    return 0;
}

// SPDX-License-Identifier: MIT
//
// Lavapipe golden of the TreeChart scene component (docs/design/chart-companion-types.md section
// 3): three 240 x 160 cells tiled into one PNG so a failing cell names the scene.
//
//   0  top-to-bottom tree fitted to the view
//   1  left-to-right tree with one subtree collapsed (reduced motion)
//   2  top-to-bottom tree zoomed to 60% and panned, so the transform path and windowing show
//
// The nodes are real scene subtrees (coloured boxes by level) placed by the style and layout
// passes from the layout rects, then captured through AppHost + Batched2DSink on Vulkan. Goldens
// come from lavapipe only: regenerate with --update-goldens on the reference host. Without a
// Vulkan device the test prints "tree-chart-golden: skipped".

#include "tessera/app/window.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/tree_chart.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif
#ifndef TESSERA_TREE_CHART_GOLDEN_DIR
#error "TESSERA_TREE_CHART_GOLDEN_DIR must point at tests/golden/gpu/tree_chart"
#endif

namespace {

using namespace tessera::ui::chart;
using tessera::ui::Node;

constexpr std::uint32_t kCellW = 240;
constexpr std::uint32_t kCellH = 160;
constexpr std::uint32_t kCells = 3;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "tree-chart-golden: " << message << "\n";
    }
    return condition;
}

tessera::ui::style::CompiledStyleSheet sheet() {
    return tessera::ui::style::compile_stylesheet(R"(
.root { background-color: #f1f5f9; }
)");
}

// 0 root; 1, 2 under the root; 3, 4 under 1; 5, 6 under 2; 7 under 3.
std::vector<TreeChartItem> items() {
    const std::int32_t parents[] = {kTreeNoParent, 0, 0, 1, 1, 2, 2, 3};
    std::vector<TreeChartItem> out(8);
    for (std::size_t i = 0; i < out.size(); ++i) {
        out[i].parent = parents[i];
        out[i].width = 80.0f;
        out[i].height = 36.0f;
    }
    return out;
}

std::unique_ptr<Node> body(std::size_t i) {
    static constexpr std::array<const char*, 4> kColors{"#1d4ed8", "#0d9488", "#d97706", "#be123c"};
    const std::size_t level = i == 0 ? 0 : (i < 3 ? 1 : (i < 7 ? 2 : 3));
    auto n = std::make_unique<Node>(900000 + i);
    n->set_element_kind("View");
    n->set_inline_style_text("width", "100%");
    n->set_inline_style_text("height", "100%");
    n->set_inline_style_text("background-color", kColors[level]);
    return n;
}

struct Cell {
    TreeDirection direction = TreeDirection::TopToBottom;
    bool collapse = false;
    bool zoomed = false;
};

std::vector<std::uint8_t> capture(const Cell& cell, bool& available) {
    TreeChartOptions options;
    options.direction = cell.direction;
    options.animation.reduced_motion = true;
    options.sibling_gap = 12.0f;
    options.level_gap = 28.0f;
    TreeChart chart(100, options, body);
    chart.set_viewport(static_cast<float>(kCellW), static_cast<float>(kCellH));
    chart.set_items(items());
    if (cell.collapse) {
        chart.set_expanded(1, false);
    }
    if (cell.zoomed) {
        chart.set_view({-10.0f, 6.0f, 0.6f});
    } else {
        chart.fit_to_view(8.0f);
    }
    Node root(1);
    root.set_element_kind("View");
    root.set_class_name("root");
    root.add_child(chart.release_root());
    tessera::app::CaptureOptions capture_options;
    capture_options.width = kCellW;
    capture_options.height = kCellH;
    capture_options.font_path = TESSERA_TEST_FONT;
    const auto frame = tessera::app::capture_frame(root, sheet(), capture_options, [] {});
    available = frame.has_value();
    return frame ? frame->rgba : std::vector<std::uint8_t>{};
}

bool update_goldens = false;

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels) {
    const std::uint32_t width = kCellW * kCells;
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_TREE_CHART_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote =
            stbi_write_png(baseline.string().c_str(), static_cast<int>(width),
                           static_cast<int>(kCellH), 4, pixels.data(), static_cast<int>(width) * 4);
        tessera::testing::out() << "tree-chart-golden: wrote " << baseline.string() << "\n";
        return expect(wrote != 0, "baseline written");
    }
    int w = 0;
    int h = 0;
    int channels = 0;
    stbi_uc* decoded = stbi_load(baseline.string().c_str(), &w, &h, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        return expect(false, "cannot read baseline " + baseline.string());
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {width, kCellH}, pixels, {static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h)},
        expected, 0);
    if (diff.mismatched != 0 || diff.size_mismatch) {
        for (std::uint32_t c = 0; c < kCells; ++c) {
            bool same = true;
            for (std::uint32_t y = 0; y < kCellH && same; ++y) {
                for (std::uint32_t x = 0; x < kCellW && same; ++x) {
                    const std::size_t at =
                        (static_cast<std::size_t>(y) * width + c * kCellW + x) * 4;
                    same = at + 3 < expected.size() &&
                           std::equal(pixels.begin() + static_cast<std::ptrdiff_t>(at),
                                      pixels.begin() + static_cast<std::ptrdiff_t>(at) + 4,
                                      expected.begin() + static_cast<std::ptrdiff_t>(at));
                }
            }
            if (!same) {
                tessera::testing::err() << "tree-chart-golden: cell " << c << " differs\n";
            }
        }
    }
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  name + " matches the lavapipe baseline bit-exactly");
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    const std::array<Cell, kCells> cells{Cell{TreeDirection::TopToBottom, false, false},
                                         Cell{TreeDirection::LeftToRight, true, false},
                                         Cell{TreeDirection::TopToBottom, false, true}};
    std::vector<std::uint8_t> sheet_pixels(static_cast<std::size_t>(kCellW) * kCells * kCellH * 4,
                                           0);
    for (std::uint32_t c = 0; c < kCells; ++c) {
        bool available = false;
        const auto pixels = capture(cells[c], available);
        if (!available) {
            tessera::testing::out() << "tree-chart-golden: skipped (Vulkan device unavailable)\n";
            return 0;
        }
        if (!expect(pixels.size() == static_cast<std::size_t>(kCellW) * kCellH * 4,
                    "the capture is one cell")) {
            return 1;
        }
        for (std::uint32_t y = 0; y < kCellH; ++y) {
            std::copy(pixels.begin() + static_cast<std::ptrdiff_t>(y) * kCellW * 4,
                      pixels.begin() + static_cast<std::ptrdiff_t>(y + 1) * kCellW * 4,
                      sheet_pixels.begin() +
                          static_cast<std::ptrdiff_t>((static_cast<std::size_t>(y) * kCells + c) *
                                                      kCellW * 4));
        }
    }
    return check_golden("tree_chart", sheet_pixels) ? 0 : 1;
}

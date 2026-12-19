// SPDX-License-Identifier: MIT
//
// Lavapipe golden of the style-engine remainder (issues #1305, #1307, #1308, #1311): five 120 x 120
// cells tiled into one PNG so a failing cell names the scene.
//
//   0  `repeat(auto-fill, minmax(40px, 1fr))`: two columns fit a 100 px grid, six items wrap
//   1  `repeat(auto-fit, minmax(30px, 1fr))` with two items: the empty third track collapses and
//      the two items stretch to half the grid each
//   2  `scroll-snap-type: y mandatory`: a scroller dragged to 95 px settles on the band edge at 120
//   3  `all: initial`: the left box keeps its rounded border and colour, the right one (all reset,
//      then a size and a colour) is a plain square
//   4  `@container not (...)` and `or`: three children of one 100 px container, the first two
//      matched by the new forms (green, blue), the third left at its default (grey)
//
// Each cell is captured through AppHost + Batched2DSink on Vulkan. Goldens come from lavapipe only:
// regenerate with `--update-goldens` on the reference host. Without a Vulkan device the test prints
// "style-remainder-golden: skipped".

#include "tessera/app/window.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_snap.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif
#ifndef TESSERA_STYLE_REMAINDER_GOLDEN_DIR
#error "TESSERA_STYLE_REMAINDER_GOLDEN_DIR must point at tests/golden/gpu/style_remainder"
#endif

namespace {

using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::style::compile_stylesheet;

constexpr std::uint32_t kCell = 120;
constexpr std::uint32_t kCells = 5;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "style-remainder-golden: " << message << "\n";
    }
    return condition;
}

tessera::ui::style::CompiledStyleSheet sheet() {
    return compile_stylesheet(R"(
.root { padding: 10px; background-color: #e5e7eb; }
.grid { width: 100px; height: 100px; display: grid; column-gap: 4px; row-gap: 4px;
        grid-auto-rows: 30px; background-color: #ffffff; }
.fill { grid-template-columns: repeat(auto-fill, minmax(40px, 1fr)); }
.fit { grid-template-columns: repeat(auto-fit, minmax(30px, 1fr)); }
.item { background-color: #3b82f6; }
.scroller { width: 100px; height: 100px; background-color: #ffffff; display: flex;
            flex-direction: column; scroll-snap-type: y mandatory; }
.band { width: 100px; height: 60px; flex-shrink: 0; scroll-snap-align: start; }
.box { width: 44px; height: 44px; margin: 4px; background-color: #ef4444;
       border: 4px solid #1e293b; border-radius: 12px; }
.reset { all: initial; width: 44px; height: 44px; margin: 4px; background-color: #22c55e; }
.row { display: flex; flex-direction: row; }
.card { container-type: inline-size; width: 100px; height: 100px; display: flex;
        flex-direction: column; background-color: #ffffff; }
.k { width: 80px; height: 24px; margin: 4px; background-color: #9ca3af; }
@container not (min-width: 150px) { .k1 { background-color: #22c55e; } }
@container (width < 50px) or (width >= 100px) { .k2 { background-color: #3b82f6; } }
@container not (width >= 100px) { .k3 { background-color: #ef4444; } }
)");
}

struct Scene {
    Scene() {
        root.set_element_kind("View");
        root.set_class_name("root");
    }

    Node& add(Node& parent, const char* kind, const char* classes) {
        auto node = std::make_unique<Node>(next_id++);
        node->set_element_kind(kind);
        node->set_class_name(classes);
        return parent.add_child(std::move(node));
    }

    Node root{1};
    NodeId next_id = 2;
};

using Prepare = std::function<void(Node&)>;

// Builds cell `cell` into `scene`; returns the node the prepare step works on (or the root).
Node* build(Scene& scene, std::uint32_t cell) {
    switch (cell) {
    case 0: {
        Node& grid = scene.add(scene.root, "View", "grid fill");
        for (int i = 0; i < 6; ++i) {
            scene.add(grid, "View", "item");
        }
        return &grid;
    }
    case 1: {
        Node& grid = scene.add(scene.root, "View", "grid fit");
        for (int i = 0; i < 2; ++i) {
            scene.add(grid, "View", "item");
        }
        return &grid;
    }
    case 2: {
        Node& scroller = scene.add(scene.root, "Scroll", "scroller");
        const std::array<const char*, 5> colors{"#ef4444", "#f59e0b", "#22c55e", "#3b82f6",
                                                "#a855f7"};
        for (const char* color : colors) {
            Node& band = scene.add(scroller, "View", "band");
            band.set_inline_style_text("background-color", color);
        }
        scroller.set_scrollable_y(true);
        return &scroller;
    }
    case 3: {
        Node& row = scene.add(scene.root, "View", "row");
        scene.add(row, "View", "box");
        scene.add(row, "View", "reset");
        return &row;
    }
    default: {
        Node& card = scene.add(scene.root, "View", "card");
        scene.add(card, "View", "k k1");
        scene.add(card, "View", "k k2");
        scene.add(card, "View", "k k3");
        return &card;
    }
    }
}

// A scroller dragged to 95 px rests on the 120 px band edge once the snap move has run.
void settle_snap(Node& scroller) {
    (void)tessera::ui::scroll_to(scroller, 0.0f, 95.0f);
    (void)tessera::ui::scroll_snap::settle(scroller);
    for (int step = 0; step < 600 && tessera::ui::advance_scroll_animation(scroller, 1.0 / 60.0);
         ++step) {
    }
}

std::vector<std::uint8_t> capture(std::uint32_t cell, bool& available) {
    Scene scene;
    Node* subject = build(scene, cell);
    tessera::app::CaptureOptions options;
    options.width = kCell;
    options.height = kCell;
    options.font_path = TESSERA_TEST_FONT;
    const auto frame = tessera::app::capture_frame(scene.root, sheet(), options, [&] {
        if (cell == 2) {
            settle_snap(*subject);
        }
    });
    available = frame.has_value();
    return frame ? frame->rgba : std::vector<std::uint8_t>{};
}

bool update_goldens = false;

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels) {
    const std::uint32_t width = kCell * kCells;
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_STYLE_REMAINDER_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote =
            stbi_write_png(baseline.string().c_str(), static_cast<int>(width),
                           static_cast<int>(kCell), 4, pixels.data(), static_cast<int>(width) * 4);
        tessera::testing::out() << "style-remainder-golden: wrote " << baseline.string() << "\n";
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
        {width, kCell}, pixels, {static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h)},
        expected, 0);
    if (diff.mismatched != 0 || diff.size_mismatch) {
        // Name the first differing cell.
        for (std::uint32_t cell = 0; cell < kCells; ++cell) {
            bool same = true;
            for (std::uint32_t y = 0; y < kCell && same; ++y) {
                for (std::uint32_t x = 0; x < kCell && same; ++x) {
                    const std::size_t at =
                        (static_cast<std::size_t>(y) * width + cell * kCell + x) * 4;
                    same = at + 3 < expected.size() &&
                           std::equal(pixels.begin() + static_cast<std::ptrdiff_t>(at),
                                      pixels.begin() + static_cast<std::ptrdiff_t>(at) + 4,
                                      expected.begin() + static_cast<std::ptrdiff_t>(at));
                }
            }
            if (!same) {
                tessera::testing::err() << "style-remainder-golden: cell " << cell << " differs\n";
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
    std::vector<std::uint8_t> sheet_pixels(static_cast<std::size_t>(kCell) * kCells * kCell * 4, 0);
    for (std::uint32_t cell = 0; cell < kCells; ++cell) {
        bool available = false;
        const auto pixels = capture(cell, available);
        if (!available) {
            tessera::testing::out()
                << "style-remainder-golden: skipped (Vulkan device unavailable)\n";
            return 0;
        }
        if (!expect(pixels.size() == static_cast<std::size_t>(kCell) * kCell * 4,
                    "the capture is one cell")) {
            return 1;
        }
        for (std::uint32_t y = 0; y < kCell; ++y) {
            std::copy(pixels.begin() + static_cast<std::ptrdiff_t>(y) * kCell * 4,
                      pixels.begin() + static_cast<std::ptrdiff_t>(y + 1) * kCell * 4,
                      sheet_pixels.begin() +
                          static_cast<std::ptrdiff_t>(
                              (static_cast<std::size_t>(y) * kCells + cell) * kCell * 4));
        }
    }
    return check_golden("style_remainder", sheet_pixels) ? 0 : 1;
}

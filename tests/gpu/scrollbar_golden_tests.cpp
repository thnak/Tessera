// SPDX-License-Identifier: MIT
//
// Lavapipe golden of the overlay scrollbar and the overscroll stretch (issue #1405,
// docs/specs/interaction-defaults-v1.md sections 7.1 and 7.4): five 120 x 120 cells of one
// scroller over five colour bands, tiled into one PNG so a failing cell names the scene.
//
//   0  the default thumb, half way down a scroll
//   1  `scrollbar-width: thin` with `scrollbar-color` (thumb and track)
//   2  the end edge pulled 40 px past the end: the bands stretch about the bottom edge
//   3  the same pull with `overscroll-effect: glow`: nothing moves, a soft band lights the edge
//   4  the same stretch with text in the last band: the glyphs scale with their box
//
// Each cell is captured through AppHost + Batched2DSink on Vulkan; `prepare` scrolls after the
// first layout, which shows the thumb (a capture that scrolls shows it until it fades). Goldens
// come from lavapipe only: regenerate with `--update-goldens` on the reference host. Without a
// Vulkan device the test prints "scrollbar-golden: skipped".

#include "tessera/app/window.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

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
#ifndef TESSERA_SCROLLBAR_GOLDEN_DIR
#error "TESSERA_SCROLLBAR_GOLDEN_DIR must point at tests/golden/gpu/scrollbar"
#endif

namespace {

using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;

constexpr std::uint32_t kCell = 120;
constexpr std::uint32_t kCells = 5;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "scrollbar-golden: " << message << "\n";
    }
    return condition;
}

tessera::ui::style::CompiledStyleSheet sheet() {
    return compile_stylesheet(R"(
.root { padding: 10px; background-color: #e5e7eb; }
.scroller { width: 100px; height: 100px; background-color: #ffffff; display: flex;
            flex-direction: column; }
.styled { scrollbar-width: thin; scrollbar-color: #f59e0b #1e293b; }
.glow { overscroll-effect: glow; }
.label { font-size: 40px; color: #ffffff; }
)");
}

struct Scene {
    explicit Scene(const char* scroller_classes, bool with_text) {
        root.set_element_kind("View");
        root.set_class_name("root");
        auto owner = std::make_unique<Node>(next_id++);
        owner->set_element_kind("Scroll");
        owner->set_class_name(scroller_classes);
        const std::array<const char*, 5> bands{"#ef4444", "#f59e0b", "#22c55e", "#3b82f6",
                                               "#a855f7"};
        for (const char* color : bands) {
            auto band = std::make_unique<Node>(next_id++);
            band->set_element_kind("View");
            band->set_inline_style_text("width", "100px");
            band->set_inline_style_text("height", "50px");
            band->set_inline_style_text("flex-shrink", "0");
            band->set_inline_style_text("background-color", color);
            if (with_text && color == bands.back()) {
                auto label = std::make_unique<Node>(next_id++);
                label->set_element_kind("Text");
                label->set_class_name("label");
                // The font's line is taller than the band, and a scroll container counts that
                // overflow; a fixed height keeps the content at five bands.
                label->set_inline_style_text("height", "50px");
                tessera::ui::PaintData data;
                data.kind = tessera::ui::PaintKind::Text;
                data.text = "Aa";
                label->set_paint_data(std::move(data));
                band->add_child(std::move(label));
            }
            owner->add_child(std::move(band));
        }
        scroller = &root.add_child(std::move(owner));
        scroller->set_scrollable_y(true);
    }

    Node root{1};
    Node* scroller = nullptr;
    tessera::ui::NodeId next_id = 2;
};

std::vector<std::uint8_t> capture(const char* classes, bool with_text,
                                  const std::function<void(Node&)>& scroll, bool& available) {
    Scene scene(classes, with_text);
    tessera::app::CaptureOptions options;
    options.width = kCell;
    options.height = kCell;
    options.font_path = TESSERA_TEST_FONT;
    const auto frame =
        tessera::app::capture_frame(scene.root, sheet(), options, [&] { scroll(*scene.scroller); });
    available = frame.has_value();
    return frame ? frame->rgba : std::vector<std::uint8_t>{};
}

bool update_goldens = false;

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels) {
    const std::uint32_t width = kCell * kCells;
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_SCROLLBAR_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote =
            stbi_write_png(baseline.string().c_str(), static_cast<int>(width),
                           static_cast<int>(kCell), 4, pixels.data(), static_cast<int>(width) * 4);
        tessera::testing::out() << "scrollbar-golden: wrote " << baseline.string() << "\n";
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
                tessera::testing::err() << "scrollbar-golden: cell " << cell << " differs\n";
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
    const auto pulled_past_the_end = [](Node& n) {
        (void)tessera::ui::scroll_to(n, 0.0f, 150.0f);
        (void)tessera::ui::scroll_continuous(n, 0.0f, 40.0f, true);
    };
    const std::array<std::function<void(Node&)>, kCells> scrolls{
        [](Node& n) { (void)tessera::ui::scroll_to(n, 0.0f, 75.0f); },
        [](Node& n) { (void)tessera::ui::scroll_to(n, 0.0f, 75.0f); }, pulled_past_the_end,
        pulled_past_the_end, pulled_past_the_end};
    const std::array<const char*, kCells> classes{"scroller", "scroller styled", "scroller",
                                                  "scroller glow", "scroller"};

    std::vector<std::uint8_t> sheet_pixels(static_cast<std::size_t>(kCell) * kCells * kCell * 4, 0);
    for (std::uint32_t cell = 0; cell < kCells; ++cell) {
        bool available = false;
        const auto pixels = capture(classes[cell], cell == 4, scrolls[cell], available);
        if (!available) {
            tessera::testing::out() << "scrollbar-golden: skipped (Vulkan device unavailable)\n";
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
    return check_golden("scrollbar", sheet_pixels) ? 0 : 1;
}

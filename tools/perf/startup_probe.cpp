// SPDX-License-Identifier: MIT
//
// startup_probe <font> <text file> [--no-glyph-page]
//
// Time to a window's first present for a screen of text (issue #1860): construction (device,
// pipelines, swapchain) and then the frames up to the first present (font load, layout, glyphs).
// Run it under a fresh XDG_CACHE_HOME for a cold launch and again for the second launch. One
// process is one sample; repeat and take the median. A diagnostic, not part of any product.

#include "tessera/app/window.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera_startup_probe_glyph_page.hpp"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fputs("usage: startup_probe <font> <text file> [--no-glyph-page]\n", stderr);
        return 2;
    }
    const bool use_page = argc < 4 || std::string_view(argv[3]) != "--no-glyph-page";

    tessera::ui::Node root{1};
    root.set_element_kind("View");
    std::ifstream lines(argv[2]);
    std::string line;
    for (tessera::ui::NodeId id = 2; std::getline(lines, line); ++id) {
        tessera::ui::Node& node = root.add_child(std::make_unique<tessera::ui::Node>(id));
        // Three sizes in turn, the ones the glyph page is baked for.
        node.set_element_kind(id % 3 == 0 ? "H" : id % 3 == 1 ? "S" : "Text");
        tessera::ui::PaintData data;
        data.kind = tessera::ui::PaintKind::Text;
        data.text = line;
        node.set_paint_data(std::move(data));
    }

    tessera::app::WindowOptions options;
    options.title = "tessera-startup-probe";
    options.width = 720;
    options.height = 640;
    options.visible = false;
    options.font_path = argv[1];
    if (use_page) {
        options.glyph_page = tessera::glyphs::startup_probe::glyph_page();
    }

    using Clock = std::chrono::steady_clock;
    const auto milliseconds = [](Clock::duration duration) {
        return std::chrono::duration<double, std::milli>(duration).count();
    };
    const Clock::time_point start = Clock::now();
    tessera::app::WindowHost window(
        root,
        tessera::ui::style::compile_stylesheet(
            "View { display: flex; flex-direction: column; background: #101418; padding: 16px; }"
            "Text { font-size: 16px; color: #e8eaed; } H { font-size: 24px; color: #ffffff; }"
            "S { font-size: 14px; color: #9aa0a6; }"),
        options);
    if (!window.available()) {
        std::fputs("startup_probe: no window backend or presentation surface\n", stderr);
        return 1;
    }
    const Clock::time_point constructed = Clock::now();
    while (!window.pump_once()) {
        if (milliseconds(Clock::now() - constructed) > 10'000.0) {
            std::fputs("startup_probe: no frame within 10 s\n", stderr);
            return 1;
        }
    }
    const Clock::time_point presented = Clock::now();
    // Run on like an app would, so the background pipeline pre-warm ends and teardown writes the
    // pipeline cache blob the second launch reads.
    while (milliseconds(Clock::now() - presented) < 500.0) {
        static_cast<void>(window.pump_once());
    }
    std::printf("page=%d page_bytes=%zu construct_ms=%.3f to_present_ms=%.3f total_ms=%.3f\n",
                use_page ? 1 : 0, options.glyph_page.size(), milliseconds(constructed - start),
                milliseconds(presented - constructed), milliseconds(presented - start));
    return 0;
}

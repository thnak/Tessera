// SPDX-License-Identifier: MIT
//
// Real-font text paint probe (#1260). The CPU benchmark scene runs on the deterministic text stub,
// so it cannot show what repainting text costs once a face is shaping it. This paints N one-line
// text nodes through `paint_scene` with a `FontPaintTextMetrics` (HarfBuzz) and prints the cost of
// the first paint and of the repeat paints of the same, unchanged text. Needs a font path; skips
// without one. Wall-clock, so it is a measurement and never a test.

#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/text/font_face.hpp"

#if defined(__GLIBC__)
#include <malloc.h>
#endif

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>
#include <utility>

namespace {

using tessera::ui::Node;
using tessera::ui::PaintData;

class CountingSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {}
    void draw_text(const tessera::ui::paint::TextDraw& run) override {
        ++runs;
        bytes += run.text.size();
    }
    std::size_t runs = 0;
    std::size_t bytes = 0;
};

class OneStyle final : public tessera::ui::paint::StyleProvider {
public:
    OneStyle() {
        style_.set("color", "#e2e8f0");
        style_.set("font-size", "14px");
    }
    tessera::ui::style::ComputedStyle compute(const Node&) override {
        return style_;
    }

private:
    tessera::ui::style::ComputedStyle style_;
};

double ms_since(std::chrono::steady_clock::time_point start) {
    return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start)
        .count();
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::puts(
            "text_paint_probe: skipped (usage: text_paint_probe <font.ttf> [nodes] [rounds])");
        return 0;
    }
    const std::size_t count = argc > 2 ? static_cast<std::size_t>(std::atoi(argv[2])) : 1000;
    const int rounds = argc > 3 ? std::atoi(argv[3]) : 20;
    auto face = tessera::ui::text::FontFace::load_from_file(argv[1]);
    if (!face) {
        std::puts("text_paint_probe: skipped (cannot load font)");
        return 0;
    }
    tessera::ui::paint::FontPaintTextMetrics metrics(*face, 1);

    Node root(1);
    root.set_bounds({0, 0, 800, static_cast<float>(count) * 24.0f});
    for (std::size_t i = 0; i < count; ++i) {
        Node& row = root.add_child(std::make_unique<Node>(static_cast<std::uint64_t>(2 + i)));
        row.set_bounds({0, static_cast<float>(i) * 24.0f, 360, 24});
        PaintData data;
        data.text = "Row " + std::to_string(i) + ": the quick brown fox " + std::to_string(i * 7);
        row.set_paint_data(std::move(data));
    }

    OneStyle styles;
    CountingSink sink;
    tessera::ui::paint::PaintContext context;
    context.text_metrics_source = &metrics;

#if defined(__GLIBC__)
    const std::size_t heap_before = mallinfo2().uordblks;
#endif
    auto start = std::chrono::steady_clock::now();
    tessera::ui::paint::paint_scene(root, styles, sink, context);
    const double first = ms_since(start);
#if defined(__GLIBC__)
    // What a paint leaves allocated is the source's caches (the draw list is not kept).
    std::printf("text_paint_probe: caches hold %.2f MB after the first paint\n",
                static_cast<double>(mallinfo2().uordblks - heap_before) / (1024.0 * 1024.0));
#endif

    start = std::chrono::steady_clock::now();
    for (int r = 0; r < rounds; ++r) {
        sink.runs = 0;
        tessera::ui::paint::paint_scene(root, styles, sink, context);
    }
    const double repeat = ms_since(start) / rounds;
    std::printf(
        "text_paint_probe: %zu text nodes, %zu runs/paint; first paint %.3f ms, repeat paint "
        "%.3f ms (%.0f ns per node)\n",
        count, sink.runs, first, repeat, repeat * 1.0e6 / static_cast<double>(count));
    return 0;
}

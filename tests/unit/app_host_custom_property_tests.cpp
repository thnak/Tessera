// SPDX-License-Identifier: MIT
//
// ADR-113 follow-up (issue #1534): a state-driven custom property drives a real frame. A node
// carries `--w` and `--c` as inline custom properties (what the generated `apply_state()` writes);
// the stylesheet reads them with `var()`. The test runs the production host (`AppHost`: style,
// layout, scene sync, damage, paint) and pins the layout/paint split the ADR promises:
//
//   * a change of a custom property that feeds `background-color` repaints and runs NO layout pass;
//   * a change of one that feeds `width` runs exactly one layout pass and moves the box;
//   * writing the value a property already has is not a change: the host idles.
//
// Headless: ManualClock, a recording paint sink. No GPU, no window, no wall clock.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <memory>
#include <vector>

namespace {

using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_host_custom_property: " << message << "\n";
    }
    return condition;
}

// Keeps the colour of every fill, so "repainted" is a fact about what reached the sink.
class RecordingSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color& color) override {
        colors.push_back(color);
    }
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color& color, float) override {
        colors.push_back(color);
    }
    std::vector<tessera::rendering::rhi::Color> colors;
};

constexpr const char* kSheet = R"(
View { width: 100%; height: 100%; }
Bar { width: var(--w, 10px); height: 20px; background-color: var(--c, #ff0000); }
)";

// One frame of the host loop; paints when due and returns the frame.
tessera::app::HostFrame run_frame(tessera::app::AppHost& host, RecordingSink& sink) {
    const tessera::app::HostFrame frame = host.begin_frame(1.0 / 60.0);
    if (frame.frame_due) {
        (void)host.paint(sink);
    }
    host.end_frame();
    return frame;
}

bool near(float left, float right) {
    return left - right < 0.01f && right - left < 0.01f;
}

} // namespace

int main() {
    Node root(1);
    root.set_element_kind("View");
    auto owned = std::make_unique<Node>(2);
    Node& bar = *owned;
    bar.set_element_kind("Bar");
    bar.set_inline_style_text("--w", "100px");
    bar.set_inline_style_text("--c", "#ff0000");
    root.add_child(std::move(owned));

    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::HostConfig config;
    config.width = 320.0f;
    config.height = 200.0f;
    tessera::app::AppHost host(root, compile_stylesheet(kSheet), loop, config);

    RecordingSink first;
    const tessera::app::HostFrame initial = run_frame(host, first);
    if (!expect(initial.frame_due, "the first frame is due") ||
        !expect(near(bar.world_bounds().width, 100.0f), "var(--w) feeds the width") ||
        !expect(!first.colors.empty() && near(first.colors.back().r, 1.0f) &&
                    near(first.colors.back().g, 0.0f),
                "var(--c) feeds the background (red)")) {
        return 1;
    }

    // Nothing changed: the host idles, no style, layout or paint work.
    {
        RecordingSink sink;
        const std::size_t runs = host.layout_runs();
        const tessera::app::HostFrame frame = run_frame(host, sink);
        if (!expect(!frame.frame_due && sink.colors.empty() && host.layout_runs() == runs,
                    "an unchanged scene presents nothing")) {
            return 2;
        }
    }

    // The same value written again is not a change (the generated update path writes on every
    // dependency change; the scene store compares the text).
    {
        RecordingSink sink;
        bar.set_inline_style_text("--c", "#ff0000");
        bar.set_inline_style_text("--w", "100px");
        const tessera::app::HostFrame frame = run_frame(host, sink);
        if (!expect(!frame.frame_due && sink.colors.empty(),
                    "rewriting the same custom property idles")) {
            return 3;
        }
    }

    // A custom property that feeds a paint-only property: repaint, no layout pass, same box.
    {
        RecordingSink sink;
        const std::size_t runs = host.layout_runs();
        bar.set_inline_style_text("--c", "#00ff00");
        const tessera::app::HostFrame frame = run_frame(host, sink);
        if (!expect(frame.frame_due, "a colour change makes a frame due") ||
            !expect(host.layout_runs() == runs, "a colour custom property runs no layout pass") ||
            !expect(near(bar.world_bounds().width, 100.0f), "the box did not move") ||
            !expect(!frame.render.redraw_plan.scissors.empty(), "the change reaches damage") ||
            !expect(!sink.colors.empty() && near(sink.colors.back().g, 1.0f) &&
                        near(sink.colors.back().r, 0.0f),
                    "the new colour (green) was painted")) {
            return 4;
        }
    }

    // A custom property that feeds a layout property: exactly one layout pass, the box moves.
    {
        RecordingSink sink;
        const std::size_t runs = host.layout_runs();
        bar.set_inline_style_text("--w", "140px");
        const tessera::app::HostFrame frame = run_frame(host, sink);
        if (!expect(frame.frame_due, "a width change makes a frame due") ||
            !expect(host.layout_runs() == runs + 1,
                    "a width custom property runs one layout pass") ||
            !expect(near(bar.world_bounds().width, 140.0f), "the box took the new width") ||
            !expect(!frame.render.redraw_plan.scissors.empty(), "the resize reaches damage")) {
            return 5;
        }
    }

    // The fallback applies when the property is unset (var(--w, 10px)).
    {
        RecordingSink sink;
        bar.clear_inline_style();
        bar.set_inline_style_text("--c", "#00ff00");
        const tessera::app::HostFrame frame = run_frame(host, sink);
        if (!expect(frame.frame_due && near(bar.world_bounds().width, 10.0f),
                    "removing the property falls back to the var() default")) {
            return 6;
        }
    }

    tessera::testing::out() << "app_host_custom_property: ok\n";
    return 0;
}

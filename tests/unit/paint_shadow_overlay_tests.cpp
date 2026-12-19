// SPDX-License-Identifier: MIT
//
// Issue #1731: an animated `box-shadow` arrives through the paint-only interpolation view. The
// authoritative style declares a static red shadow; the view's sample carries `none` (and later
// a green shadow). Paint must follow the sample — `ComputedStyle::set` drops the derived paint
// parse and shadow list, so the overlaid copy re-parses — and a `none` sample must clear the
// static shadow instead of leaving it painted. The sink is the flattening recording sink (no
// one-shape shadow), so the CPU twin path proves the overlay the same way the GPU path does.

#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::PaintStats;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

constexpr Rect kNode{10, 10, 50, 40};

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "paint_shadow_overlay: " << message << "\n";
    }
    return condition;
}

class StubStyles final : public StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    ComputedStyle compute(const Node& node) override {
        return styles_[node.id()];
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

struct Op {
    Rect rect;
    Color color;
};

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect& rect, const Color& color) override {
        ops.push_back({rect, color});
    }
    void fill_rounded_rect(const Rect& rect, const Color& color, float) override {
        ops.push_back({rect, color});
    }
    std::vector<Op> ops;
};

} // namespace

int main() {
    Node node(1);
    node.set_bounds(kNode);
    ComputedStyle style;
    style.set("box-shadow", "4px 0 0 0 #ff0000");
    style.set("background-color", "#0000ff");
    StubStyles styles;
    styles.set(1, style);

    tessera::ui::frame::PaintSamples samples;
    {
        auto overlaid = tessera::ui::style::SampledPaintValues{};
        overlaid.box_shadow = tessera::ui::style::BoxShadowListValue{};
        samples[1].paint =
            std::make_shared<const tessera::ui::style::SampledPaintValues>(std::move(overlaid));
    }
    const tessera::ui::frame::InterpolationPaintView cleared(&samples);
    RecordingSink cleared_sink;
    tessera::ui::paint::PaintContext cleared_context;
    cleared_context.view = &cleared;
    const PaintStats cleared_stats = paint_scene(node, styles, cleared_sink, cleared_context);
    bool ok = expect(cleared_stats.shadows == 0,
                     "a `none` animated shadow clears the static shadow at paint");

    {
        auto overlaid = tessera::ui::style::SampledPaintValues{};
        tessera::ui::style::BoxShadowListValue shadow;
        shadow.count = 1;
        shadow.items[0].offset_x = 4.0f;
        shadow.items[0].color = tessera::ui::style::ColorRgba{0.0f, 1.0f, 0.0f, 1.0f};
        overlaid.box_shadow = shadow;
        samples[1].paint =
            std::make_shared<const tessera::ui::style::SampledPaintValues>(std::move(overlaid));
    }
    const tessera::ui::frame::InterpolationPaintView green(&samples);
    RecordingSink green_sink;
    tessera::ui::paint::PaintContext green_context;
    green_context.view = &green;
    const PaintStats green_stats = paint_scene(node, styles, green_sink, green_context);
    ok = expect(green_stats.shadows == 1 && !green_sink.ops.empty() &&
                    green_sink.ops.front().color.g > 0.9f && green_sink.ops.front().color.r < 0.1f,
                "an animated shadow's colour reaches paint, not the static one") &&
         ok;
    if (!ok) {
        tessera::testing::err() << "paint_shadow_overlay: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "paint_shadow_overlay: ok\n";
    return 0;
}

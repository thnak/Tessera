// SPDX-License-Identifier: MIT
//
// ADR-085 slice 7 remainder: steady animation frames of typed paint values (shadows, clip-path,
// background layers/geometry, filters and mask-image) sample, blend, overlay and paint without
// any CSS text parse. Deterministic: no clock, fonts, network or GPU.

#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <limits>
#include <map>
#include <memory>
#include <vector>

namespace {

using tessera::rendering::rhi::Color;
using tessera::rendering::rhi::Rect;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::animation::AnimationInput;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::animation::KeyframeTiming;
using tessera::ui::frame::capture_paint_sample;
using tessera::ui::frame::interpolate_paint_samples;
using tessera::ui::frame::InterpolationPaintView;
using tessera::ui::frame::PaintSamples;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintContext;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::Declaration;
using tessera::ui::style::KeyframeBlock;
using tessera::ui::style::KeyframeStep;
using tessera::ui::style::kParseCountersEnabled;
using tessera::ui::style::parse_count;
using tessera::ui::style::ParseKind;
using tessera::ui::style::reset_parse_counts;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "typed_paint_animation: " << message << "\n";
    }
    return condition;
}

bool no_parses() {
    return parse_count(ParseKind::Color) == 0 && parse_count(ParseKind::Length) == 0 &&
           parse_count(ParseKind::Number) == 0 && parse_count(ParseKind::Time) == 0;
}

class StubStyles final : public StyleProvider {
public:
    ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

class RecordingSink final : public PaintSink {
public:
    void fill_rect(const Rect&, const Color&) override {
        ++fills;
    }
    void fill_rounded_rect(const Rect&, const Color&, float) override {
        ++fills;
    }
    std::size_t fills = 0;
};

KeyframeBlock paint_block() {
    KeyframeBlock block;
    block.name = "paint";
    const auto step = [&](double offset, const char* shadow, const char* text_shadow,
                          const char* clip, const char* image, const char* size,
                          const char* position, const char* repeat, const char* filter,
                          const char* glass, const char* mask, const char* opacity,
                          const char* width) {
        block.steps.push_back(KeyframeStep{offset,
                                           {Declaration{"box-shadow", shadow, false, 0},
                                            Declaration{"text-shadow", text_shadow, false, 0},
                                            Declaration{"clip-path", clip, false, 0},
                                            Declaration{"background-image", image, false, 0},
                                            Declaration{"background-size", size, false, 0},
                                            Declaration{"background-position", position, false, 0},
                                            Declaration{"background-repeat", repeat, false, 0},
                                            Declaration{"filter", filter, false, 0},
                                            Declaration{"backdrop-filter", glass, false, 0},
                                            Declaration{"mask-image", mask, false, 0},
                                            Declaration{"opacity", opacity, false, 0},
                                            Declaration{"width", width, false, 0}}});
    };
    step(0.0, "0px 0px 0px 0px #ff0000", "0px 0px 0px #ff0000", "inset(0px 0px 0px 0px)",
         "linear-gradient(90deg, #ff0000 0%, #ff0000 100%)", "100% 100%", "0% 0%", "no-repeat",
         "blur(0px)", "blur(0px)", "linear-gradient(90deg, #000000 0%, #000000 100%)", "0.25",
         "10px");
    step(100.0, "12px 4px 8px 2px #0000ff", "4px 6px 2px #0000ff", "inset(10px 20px 30px 40px)",
         "linear-gradient(90deg, #0000ff 0%, #0000ff 100%)", "100% 50%", "50% 50%", "repeat",
         "blur(4px)", "blur(6px)", "linear-gradient(90deg, #ffffff 0%, #ffffff 100%)", "0.75",
         "30px");
    return block;
}

bool steady_typed_paint_animation_parses_nothing() {
    Node root(1);
    root.set_bounds({0.0f, 0.0f, 100.0f, 100.0f});
    StubStyles styles;
    ComputedStyle base;
    base.set("color", "white");
    base.set("box-shadow", "1px 1px 1px #000000");
    styles.set(1, base);

    AnimationRuntime runtime;
    KeyframeTiming timing;
    timing.duration = 1.0;
    timing.iterations = std::numeric_limits<double>::infinity();
    runtime.start(AnimationInput{1, paint_block(), timing, {}, "", false});

    PaintSamples previous;
    bool ok = true;
    for (int frame = 0; frame < 6 && ok; ++frame) {
        reset_parse_counts();
        const auto tick = runtime.tick(0.05);
        ok = expect(tick.samples.size() == 1, "one animation sample per tick") && ok;
        if (tick.samples.empty()) {
            break;
        }
        const auto& sample = tick.samples.front();
        ok = expect(sample.paint && sample.paint->box_shadow && sample.paint->text_shadow &&
                        sample.paint->clip_path && sample.paint->background_image &&
                        sample.paint->background_size && sample.paint->background_position &&
                        sample.paint->background_repeat && sample.paint->filter &&
                        sample.paint->backdrop_filter && sample.paint->mask_image &&
                        !sample.raw_paint,
                    "every paint-only value is sampled typed") &&
             ok;
        PaintSamples current;
        capture_paint_sample(current, root, sample.declarations,
                             sample.transform ? &*sample.transform : nullptr, sample.paint,
                             sample.raw_paint);
        ok = expect(current.size() == 1 && current.at(1).paint && current.at(1).paint->box_shadow,
                    "paint capture keeps the typed sample") &&
             ok;
        PaintSamples interpolated = interpolate_paint_samples(previous, current, 0.5);
        if (interpolated.empty()) {
            interpolated = current;
        }
        InterpolationPaintView view(std::move(interpolated));
        PaintContext context;
        context.view = &view;
        RecordingSink sink;
        (void)paint_scene(root, styles, sink, context);
        ok = expect(no_parses(), "steady sample/capture/blend/paint parse nothing") && ok;
        previous = std::move(current);
        if (!kParseCountersEnabled) {
            break;
        }
    }
    return ok;
}

} // namespace

int main() {
    if (!steady_typed_paint_animation_parses_nothing()) {
        tessera::testing::err() << "typed_paint_animation: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "typed_paint_animation: ok\n";
    return 0;
}

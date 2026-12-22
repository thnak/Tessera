// SPDX-License-Identifier: MIT
//
// ADR-085 slice 7 remainder: steady animation frames of typed paint values (shadows, clip-path,
// background layers/geometry, filters and mask-image) sample, blend, overlay and paint without
// any CSS text parse, and an animated `d` adds nothing to the process-wide value table (it is
// append-only, so a morph that reached a computed style as text leaked one path per painted frame).
// Deterministic: no clock, fonts, network or GPU.

#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/frame_interpolation.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace {

namespace animation = tessera::ui::animation;
namespace frame = tessera::ui::frame;
namespace style = tessera::ui::style;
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

bool g_morph_ok = true;

void report(bool condition, const char* message) {
    g_morph_ok = expect(condition, message) && g_morph_ok;
}

std::size_t interned() {
    return style::inline_typed_tables().aggregates.size();
}

const style::PathDataValue* overlaid_path(const frame::PaintSamples& samples,
                                          style::ComputedStyle& computed) {
    const frame::InterpolationPaintView view{samples};
    view.overlay_style(1, computed);
    const style::SampledPaintValues* overlay = computed.paint_overlay();
    return overlay != nullptr && overlay->path_data ? &*overlay->path_data : nullptr;
}

void steady_morph_interns_nothing() {
    Node node(1);
    style::KeyframeBlock block;
    block.name = "morph";
    block.steps.push_back(style::KeyframeStep{
        0.0, {style::Declaration{"d", "M 0 0 C 0 4 4 4 4 0 L 10 0 Z", false, 0}}});
    block.steps.push_back(style::KeyframeStep{
        100.0, {style::Declaration{"d", "M 0 0 C 0 9 9 9 9 0 L 31 7 Z", false, 0}}});
    KeyframeTiming timing;
    timing.duration = 1.0;
    timing.iterations = std::numeric_limits<double>::infinity();
    AnimationRuntime runtime;
    runtime.start(AnimationInput{1, block, timing, {}, "", false});

    frame::PaintSamples previous;
    std::size_t warm = 0;
    bool typed = true;
    bool blended = false;
    for (int tick_index = 0; tick_index < 200; ++tick_index) {
        const auto tick = runtime.tick(0.0137);
        frame::PaintSamples current;
        for (const auto& sample : tick.samples) {
            frame::capture_paint_sample(current, node, sample.declarations, nullptr, sample.paint,
                                        sample.raw_paint);
        }
        style::ComputedStyle at_tick;
        const style::PathDataValue* const now = overlaid_path(current, at_tick);
        style::ComputedStyle between;
        const style::PathDataValue* const mixed =
            overlaid_path(frame::interpolate_paint_samples(previous, current, 0.3), between);
        typed = typed && now != nullptr && mixed != nullptr && now->commands.size() == 4;
        blended = blended || (now != nullptr && mixed != nullptr && !(*now == *mixed));
        previous = std::move(current);
        if (tick_index == 9) {
            warm = interned();
        }
    }
    report(typed, "every frame hands paint typed path data");
    report(blended, "a frame between two ticks paints a blended path");
    report(interned() == warm, "a steady morph adds nothing to the process-wide value table");
}

// Keyframes without typed forms are blended as text; the sampler types the result.
void text_only_path_is_typed() {
    Node node(1);
    style::KeyframeBlock block;
    block.steps.push_back(
        style::KeyframeStep{0.0, {style::Declaration{"d", "M 0 0 L 10 0", false, 0}}});
    block.steps.push_back(
        style::KeyframeStep{100.0, {style::Declaration{"d", "M 0 0 L 30 0", false, 0}}});
    const std::size_t before = interned();
    bool typed = true;
    for (int i = 1; i < 20; ++i) {
        std::vector<style::Declaration> declarations;
        std::shared_ptr<const style::SampledPaintValues> paint;
        std::shared_ptr<const style::SampledRawPaintValues> raw;
        animation::sample_keyframes_into(declarations, block, KeyframeTiming{}, 0.05 * i, nullptr,
                                         nullptr, &paint, &raw);
        frame::PaintSamples samples;
        frame::capture_paint_sample(samples, node, declarations, nullptr, paint, raw);
        style::ComputedStyle computed;
        const style::PathDataValue* const path = overlaid_path(samples, computed);
        typed = typed && path != nullptr && path->commands.size() == 2 &&
                std::abs(path->commands[1].p0.x - (10.0f + static_cast<float>(i))) < 0.001f;
    }
    report(typed, "path text without a typed form leaves the sampler typed");
    report(interned() == before, "a text-only morph interns nothing");
}

void none_clears_the_override() {
    Node node(1);
    frame::PaintSamples samples;
    frame::capture_paint_sample(
        samples, node, std::vector<style::Declaration>{style::Declaration{"d", "none", false, 0}});
    style::ComputedStyle computed;
    computed.set("d", "M 0 0 L 1 1");
    const style::PathDataValue* const path = overlaid_path(samples, computed);
    const auto text = computed.keyword_or_raw(style::PropertyId::D);
    report(path == nullptr && text && *text == "none", "an animated `d: none` still applies");
}

} // namespace

int main() {
    steady_morph_interns_nothing();
    text_only_path_is_typed();
    none_clears_the_override();
    if (!steady_typed_paint_animation_parses_nothing() || !g_morph_ok) {
        tessera::testing::err() << "typed_paint_animation: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "typed_paint_animation: ok\n";
    return 0;
}

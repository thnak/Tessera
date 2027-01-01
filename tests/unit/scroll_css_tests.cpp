// SPDX-License-Identifier: MIT
//
// Issue #1721 slice 2: CSS `animation-timeline: scroll()` flowing through the frame pipeline.
// The runtime seam itself (progress math, wake, mapping) is pinned by `scroll_timeline` and
// `scroll_timeline_wake`; this suite pins the wiring the brief asks for: `scroll()` binds the
// pipeline's root-scroller pair (both axes in one frame), the offset syncs before the tick so
// a moved offset samples this frame, a settled offset re-dirties nothing and keeps nothing
// awake, the shorthand never carries a timeline, a timeline without `animation-name` does
// nothing, and a restyle that changes the timeline rebinds a running entry. Deterministic:
// scripted offsets only, no wall clock.

#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/animation_style.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/scroll_timeline.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::rendering::DamageAccumulator;
using tessera::rendering::DamageConfig;
using tessera::rendering::rhi::Extent2D;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Dirty;
using tessera::ui::DirtyPass;
using tessera::ui::has_flag;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::animation::AnimationTickResult;
using tessera::ui::animation::parse_style_animations;
using tessera::ui::animation::ScrollAxis;
using tessera::ui::animation::ScrollTimeline;
using tessera::ui::animation::ScrollTimelinePair;
using tessera::ui::animation::start_style_animations;
using tessera::ui::animation::sync_style_animations;
using tessera::ui::frame::FramePipeline;
using tessera::ui::frame::FrameTick;
using tessera::ui::layout::DamageTracker;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::Declaration;
using tessera::ui::style::KeyframeBlock;
using tessera::ui::style::KeyframeStep;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scroll_css: " << message << "\n";
    }
    return condition;
}

bool near(double lhs, double rhs, double tolerance = 0.001) {
    return std::abs(lhs - rhs) <= tolerance;
}

KeyframeBlock rise_block() {
    KeyframeBlock block;
    block.name = "scrub";
    block.steps.push_back(KeyframeStep{0.0, {Declaration{"opacity", "0", false, 0}}});
    block.steps.push_back(KeyframeStep{100.0, {Declaration{"opacity", "1", false, 0}}});
    return block;
}

KeyframeBlock fade_block() {
    KeyframeBlock block;
    block.name = "fade";
    block.steps.push_back(KeyframeStep{0.0, {Declaration{"width", "0px", false, 0}}});
    block.steps.push_back(KeyframeStep{100.0, {Declaration{"width", "10px", false, 0}}});
    return block;
}

ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle style;
    for (const auto& [property, value] : values) {
        style.set(property, value);
    }
    return style;
}

class StubStyles final : public StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

void clear_tree(Node& node) {
    node.clear_dirty(Dirty::All);
    for (const auto& child : node.children()) {
        clear_tree(*child);
    }
}

// The sampled `property` value for `target` in one pipeline tick (-1 when absent).
double sampled(const FrameTick& tick, std::uint64_t target, const char* property) {
    if (tick.animation == nullptr) {
        return -1.0;
    }
    for (const auto& sample : tick.animation->samples) {
        if (sample.target != target) {
            continue;
        }
        for (const auto& declaration : sample.declarations) {
            if (declaration.property == property) {
                return std::stod(declaration.value);
            }
        }
    }
    return -1.0;
}

bool held_sample(const FrameTick& tick, std::uint64_t target) {
    if (tick.animation == nullptr) {
        return false;
    }
    for (const auto& sample : tick.animation->samples) {
        if (sample.target == target) {
            return sample.held;
        }
    }
    return false;
}

// Parser/registry slice: timeline beside the shorthand, timeline-only inertness, unsupported
// rejection.
bool style_parse_tests() {
    bool ok = true;
    // The shorthand carries no timeline, so the longhand applies on top of it (the usual web form).
    const ComputedStyle shorthand =
        styled({{"animation", "scrub 1s linear"}, {"animation-timeline", "scroll()"}});
    const auto parsed_shorthand = parse_style_animations(shorthand);
    ok = expect(parsed_shorthand.ok && parsed_shorthand.animations.size() == 1 &&
                    parsed_shorthand.animations[0].timeline_bound,
                "timeline longhand applies beside the shorthand") &&
         ok;

    // `animation-timeline` without `animation-name` starts nothing (longhands inert alone).
    const ComputedStyle timeline_only = styled({{"animation-timeline", "scroll()"}});
    const std::vector<KeyframeBlock> blocks = {rise_block()};
    AnimationRuntime idle_runtime;
    ok = expect(start_style_animations(idle_runtime, 3, timeline_only, blocks).empty() &&
                    idle_runtime.empty(),
                "timeline without a name starts nothing") &&
         ok;

    // Issue #1721 slice 3: `view()` parses and binds; with no view pair supplied the entry is
    // clock-driven (the scene-free contract), while a named timeline still rejects the list.
    const ComputedStyle view_style = styled({{"animation-name", "scrub"},
                                             {"animation-duration", "1s"},
                                             {"animation-timing-function", "linear"},
                                             {"animation-timeline", "view()"}});
    AnimationRuntime viewed;
    ok = expect(start_style_animations(viewed, 4, view_style, blocks).size() == 1 &&
                    viewed.entries()[0].timeline == nullptr,
                "view() without a pair stays clock-driven") &&
         ok;
    const ComputedStyle named_style = styled({{"animation-name", "scrub"},
                                              {"animation-duration", "1s"},
                                              {"animation-timing-function", "linear"},
                                              {"animation-timeline", "--hero"}});
    AnimationRuntime rejected;
    ok =
        expect(start_style_animations(rejected, 4, named_style, blocks).empty() && rejected.empty(),
               "named timeline starts nothing") &&
        ok;
    ok = expect(sync_style_animations(rejected, 4, named_style, blocks).ok == false,
                "named timeline sync reports not-ok") &&
         ok;
    return ok;
}

// Both axes bind through one pair: `scroll()` (Y) scrubs on the Y offset while a sibling
// `scroll(x)` on another node scrubs on the X offset, in the same tick.
bool both_axes_tests() {
    bool ok = true;
    ScrollTimeline x_timeline;
    x_timeline.set_axis(ScrollAxis::X);
    ScrollTimeline y_timeline;
    y_timeline.set_axis(ScrollAxis::Y);
    x_timeline.set_axis_metrics(0.0F, 100.0F, 600.0F);
    y_timeline.set_axis_metrics(0.0F, 100.0F, 600.0F);
    const ScrollTimelinePair pair{&x_timeline, &y_timeline};
    const std::vector<KeyframeBlock> blocks = {rise_block(), fade_block()};

    AnimationRuntime runtime;
    const ComputedStyle y_style = styled({{"animation-name", "scrub"},
                                          {"animation-duration", "1s"},
                                          {"animation-timing-function", "linear"},
                                          {"animation-timeline", "scroll()"}});
    const ComputedStyle x_style = styled({{"animation-name", "fade"},
                                          {"animation-duration", "1s"},
                                          {"animation-timing-function", "linear"},
                                          {"animation-timeline", "scroll(x)"}});
    const auto y_ids = sync_style_animations(runtime, 10, y_style, blocks, {}, pair);
    const auto x_ids = sync_style_animations(runtime, 11, x_style, blocks, {}, pair);
    ok = expect(y_ids.ok && y_ids.ids.size() == 1 && x_ids.ok && x_ids.ids.size() == 1,
                "both axis styles start") &&
         ok;
    ok = expect(runtime.entries()[0].timeline == &y_timeline &&
                    runtime.entries()[1].timeline == &x_timeline,
                "each spec borrows its axis timeline") &&
         ok;

    x_timeline.set_axis_metrics(250.0F, 100.0F, 600.0F); // X progress 0.5
    AnimationTickResult tick;
    runtime.tick_into(tick, 0.016);
    const std::string* width = nullptr;
    for (const auto& sample : tick.samples) {
        if (sample.target == 11 && !sample.declarations.empty()) {
            width = &sample.declarations[0].value;
        }
    }
    ok = expect(width != nullptr && near(std::stod(*width), 5.0), "scroll(x) midpoint samples") &&
         ok;
    return ok;
}

// Pipeline scrub: root scroller 100px viewport / 600px content (extent 500), a `scroll()`
// child scrubbing opacity, a time-driven sibling. Offsets 0 / 250 / 500 / back to 125;
// a settled repeat tick must re-dirty nothing and keep nothing awake.
bool pipeline_scrub_tests() {
    bool ok = true;
    Node root(1);
    root.set_bounds({0, 0, 200, 100});
    root.set_scrollable_y(true);
    root.set_content_size(200.0F, 600.0F);
    Node& scrub_node = root.add_child(std::make_unique<Node>(2));
    scrub_node.set_bounds({0, 0, 50, 50});
    Node& timed_node = root.add_child(std::make_unique<Node>(3));
    timed_node.set_bounds({60, 0, 50, 50});
    clear_tree(root);

    StubStyles styles;
    styles.set(2, styled({{"animation-name", "scrub"},
                          {"animation-duration", "1s"},
                          {"animation-timing-function", "linear"},
                          {"animation-fill-mode", "both"},
                          {"animation-timeline", "scroll()"}}));
    styles.set(3, styled({{"animation-name", "fade"},
                          {"animation-duration", "10s"},
                          {"animation-timing-function", "linear"}}));

    ManualClock clock;
    RuntimeLoop loop(clock);
    AnimationRuntime animations;
    DamageAccumulator damage(DamageConfig{Extent2D{200, 200}, 8});
    DamageTracker tracker;
    DirtyPass dirty;
    FramePipeline pipeline(animations, loop, tracker, damage, dirty);
    const std::vector<KeyframeBlock> blocks = {rise_block(), fade_block()};
    pipeline.set_style_keyframes(&blocks);

    // Prime one frame so the style bridge starts both animations from their styles.
    scrub_node.mark_dirty(Dirty::Style);
    FrameTick tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    ok = expect(animations.active() == 2, "pipeline starts scrub and time entries") && ok;
    // First sample at offset 0 is the from-value (and the pipeline timelines read progress 0).
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 0.0), "offset 0 samples the from value") && ok;
    ok = expect(near(pipeline.root_scroll_timeline(ScrollAxis::Y).progress(), 0.0),
                "root Y progress 0 at offset 0") &&
         ok;
    clear_tree(root);

    // Mid-scroll: progress 0.5, bit-equal to the slice-1 expectation (opacity 0.5).
    ok = expect(root.set_scroll_offset(0.0F, 250.0F), "scroll to midpoint applies") && ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 0.5), "midpoint samples 0.5") && ok;
    ok = expect(near(pipeline.root_scroll_timeline(ScrollAxis::Y).progress(), 0.5),
                "root Y progress 0.5 at midpoint") &&
         ok;
    ok = expect(tick.animation != nullptr && tick.animation->keep_awake,
                "moved offset keeps the loop awake") &&
         ok;
    (void)pipeline.finish_frame(root);
    clear_tree(root);

    // Settled offset, same tick again: no wake, no re-dirty, sample still delivered held.
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 0.5), "settled offset re-samples 0.5") && ok;
    // `keep_awake` aggregates every entry, so the still-running time sibling keeps it true;
    // the scrub side's settle is pinned by held + no re-dirty below (and at runtime level by
    // `scroll_timeline_wake`).
    ok = expect(sampled(tick, 3, "width") > 0.0, "time sibling unaffected at settled offset") && ok;
    ok = expect(held_sample(tick, 2), "settled scrub sample is held") && ok;
    ok = expect(!has_flag(scrub_node.dirty(), Dirty::Paint) &&
                    !has_flag(scrub_node.dirty(), Dirty::Render),
                "settled scrub does not re-dirty its node") &&
         ok;
    clear_tree(root);

    // End of the extent, then scrub back: no fill trap.
    ok = expect(root.set_scroll_offset(0.0F, 500.0F), "scroll to end applies") && ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 1.0), "end samples the end value") && ok;
    clear_tree(root);
    ok = expect(root.set_scroll_offset(0.0F, 125.0F), "scrub back applies") && ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 0.25), "scrub back samples 0.25") && ok;

    // The time-driven sibling advanced on dt alone all along (10s over the ticks above).
    ok = expect(sampled(tick, 3, "width") > 0.0, "time sibling advanced on dt") && ok;
    return ok;
}

// Restyle rebind: `none` -> `scroll()` on a running name stops and restarts the entry bound
// to the pipeline timeline; the next tick samples from progress, not the clock.
bool pipeline_rebind_tests() {
    bool ok = true;
    Node root(1);
    root.set_bounds({0, 0, 200, 100});
    root.set_scrollable_y(true);
    root.set_content_size(200.0F, 600.0F);
    Node& target = root.add_child(std::make_unique<Node>(2));
    target.set_bounds({0, 0, 50, 50});
    clear_tree(root);

    StubStyles styles;
    styles.set(2, styled({{"animation-name", "scrub"},
                          {"animation-duration", "1s"},
                          {"animation-timing-function", "linear"}}));

    ManualClock clock;
    RuntimeLoop loop(clock);
    AnimationRuntime animations;
    DamageAccumulator damage(DamageConfig{Extent2D{200, 200}, 8});
    DamageTracker tracker;
    DirtyPass dirty;
    FramePipeline pipeline(animations, loop, tracker, damage, dirty);
    const std::vector<KeyframeBlock> blocks = {rise_block()};
    pipeline.set_style_keyframes(&blocks);

    target.mark_dirty(Dirty::Style);
    FrameTick tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    ok = expect(animations.active() == 1 && animations.entries()[0].timeline == nullptr,
                "plain style starts clock-driven") &&
         ok;
    const auto clock_id = animations.entries()[0].id;
    tick = pipeline.tick(root, 0.25);
    ok = expect(near(sampled(tick, 2, "opacity"), 0.25), "clock run samples 0.25") && ok;
    clear_tree(root);

    // Restyle: add the timeline at a half-scrolled offset. The next tick must sample progress
    // (0.5), not the restarted clock (which would read near 0).
    ok = expect(root.set_scroll_offset(0.0F, 250.0F), "half-scroll applies") && ok;
    styles.set(2, styled({{"animation-name", "scrub"},
                          {"animation-duration", "1s"},
                          {"animation-timing-function", "linear"},
                          {"animation-timeline", "scroll()"}}));
    target.mark_dirty(Dirty::Style);
    tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    ok = expect(animations.active() == 1 && animations.entries()[0].timeline ==
                                                &pipeline.root_scroll_timeline(ScrollAxis::Y),
                "restyle rebinds to the root timeline") &&
         ok;
    ok = expect(animations.entries()[0].id != clock_id, "rebind restarts the entry") && ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 0.5), "rebound entry samples progress") && ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = style_parse_tests() && ok;
    ok = both_axes_tests() && ok;
    ok = pipeline_scrub_tests() && ok;
    ok = pipeline_rebind_tests() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "scroll_css: ok\n";
    return 0;
}

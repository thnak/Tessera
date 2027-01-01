// SPDX-License-Identifier: MIT
//
// Issue #1721: `animation-range` — the grammar, the range-to-progress mapping on scroll() and
// view() timelines, and the frame pipeline scrubbing a narrowed range (held outside it, restyle
// rebind, and the same sample cold and incrementally). Scripted offsets only, no wall clock.

#include "tessera/ui/animation/animation_range.hpp"
#include "view_css_test_support.hpp"

using namespace view_css_support;
using tessera::ui::animation::AnimationRange;
using tessera::ui::animation::parse_animation_range;
using tessera::ui::animation::range_progress;
using tessera::ui::animation::ScrollTimeline;
using tessera::ui::animation::ViewTimeline;

namespace {

bool parse_tests() {
    bool ok = true;
    AnimationRange range;
    ok =
        expect(parse_animation_range("normal", range) && range == AnimationRange{}, "normal") && ok;
    ok = expect(parse_animation_range("0% 100%", range) && range == AnimationRange{},
                "explicit whole range is normal") &&
         ok;
    ok = expect(parse_animation_range(" 0 500PX ", range) && range.start.px == 0.0 &&
                    range.end.px == 500.0 && range.end.fraction == 0.0,
                "px range") &&
         ok;
    ok =
        expect(parse_animation_range("contain", range) && range.start.phase == ViewPhase::Contain &&
                   range.end.phase == ViewPhase::Contain && range.end.fraction == 1.0,
               "bare phase spans it") &&
        ok;
    ok = expect(parse_animation_range("entry 25% exit 75%", range) &&
                    range.start.phase == ViewPhase::Entry && range.start.fraction == 0.25 &&
                    range.end.phase == ViewPhase::Exit && range.end.fraction == 0.75,
                "two phases") &&
         ok;
    ok = expect(parse_animation_range("20%", range) && range.start.fraction == 0.2 &&
                    range.end.fraction == 1.0,
                "start only") &&
         ok;
    for (const char* bad : {"", "500", "50vh", "bogus", "entry 10% bogus", "0% 50% 60%",
                            "entry 0% exit 100% cover", "calc(1px)"}) {
        ok = expect(!parse_animation_range(bad, range), bad) && ok;
    }
    return ok;
}

double on_scroll(const ScrollTimeline& timeline, const char* text) {
    AnimationRange range;
    return parse_animation_range(text, range) ? range_progress(timeline, false, range) : -1.0;
}

double on_view(const ViewTimeline& timeline, const char* text) {
    AnimationRange range;
    return parse_animation_range(text, range) ? range_progress(*timeline.timeline(), true, range)
                                              : -1.0;
}

bool mapping_tests() {
    bool ok = true;
    ScrollTimeline scroll;
    scroll.set_axis_metrics(100.0F, 100.0F, 500.0F); // offset 100 of 400
    ok = expect(near(on_scroll(scroll, "0 200px"), 0.5), "scroll px") && ok;
    ok = expect(near(on_scroll(scroll, "0% 50%"), 0.5), "scroll percent") && ok;
    ok = expect(near(on_scroll(scroll, "150px 250px"), 0.0), "before the range holds 0") && ok;
    ok = expect(near(on_scroll(scroll, "0 50px"), 1.0), "past the range holds 1") && ok;
    ok = expect(near(on_scroll(scroll, "entry"), 0.25), "phase names mean nothing on scroll()") &&
         ok;

    // A pinned section: 300 tall in a 100 scrollport, its start 100 above the scrollport start.
    ViewTimeline tall;
    tall.set_cover(200.0F, 300.0F, 300.0F, 100.0F); // travelled 200 of cover 400
    ok = expect(near(on_view(tall, "contain"), 0.5), "tall contain") && ok;
    ok = expect(near(on_view(tall, "entry"), 1.0), "tall entry done") && ok;
    ok = expect(near(on_view(tall, "exit"), 0.0), "tall exit not started") && ok;
    ok = expect(near(on_view(tall, "entry-crossing"), 200.0 / 300.0), "tall entry-crossing") && ok;
    ok = expect(near(on_view(tall, "cover 25% cover 75%"), 0.5), "cover sub-range") && ok;

    // A small subject: 40 tall, halfway through entering.
    ViewTimeline small;
    small.set_cover(80.0F, 40.0F, 0.0F, 100.0F);
    ok = expect(near(on_view(small, "entry"), 0.5), "small entry") && ok;
    ok = expect(near(on_view(small, "entry 0% entry 50%"), 1.0), "half of entry") && ok;
    ok = expect(near(on_view(small, "contain"), 0.0), "small contain not started") && ok;
    return ok;
}

struct Scene {
    Node root{1};
    Node& hero = root.add_child(std::make_unique<Node>(2));
    StubStyles styles;
    ManualClock clock;
    RuntimeLoop loop{clock};
    AnimationRuntime animations;
    DamageAccumulator damage{DamageConfig{Extent2D{200, 200}, 8}};
    DamageTracker tracker;
    DirtyPass dirty;
    FramePipeline pipeline{animations, loop, tracker, damage, dirty};
    std::vector<KeyframeBlock> blocks{rise_block()};

    // The canonical web form: the shorthand with no duration, then the longhands.
    explicit Scene(const char* range) {
        root.set_bounds({0, 0, 200, 100});
        root.set_scrollable_y(true);
        root.set_content_size(200.0F, 600.0F);
        hero.set_bounds({0, 0, 50, 50});
        pipeline.set_style_keyframes(&blocks);
        restyle(range);
    }

    void restyle(const char* range) {
        styles.set(2, styled({{"animation", "scrub linear both"},
                              {"animation-timeline", "scroll()"},
                              {"animation-range", range}}));
        clear_tree(root);
        hero.mark_dirty(Dirty::Style);
        const FrameTick tick = pipeline.tick(root, 0.016);
        (void)pipeline.sync_style(root, styles, tick, true);
    }

    FrameTick at(float offset) {
        clear_tree(root);
        (void)root.set_scroll_offset(0.0F, offset);
        return pipeline.tick(root, 0.016);
    }
};

bool pipeline_tests() {
    bool ok = true;
    Scene scene("0 200px");
    ok = expect(near(sampled(scene.at(100.0F), 2, "opacity"), 0.5), "halfway through range") && ok;
    ok = expect(near(sampled(scene.at(200.0F), 2, "opacity"), 1.0), "range end") && ok;

    // The timeline moves but the range does not: held, no re-dirty, no wake.
    const FrameTick past = scene.at(300.0F);
    ok = expect(near(sampled(past, 2, "opacity"), 1.0), "past the range holds the end") && ok;
    ok = expect(held_sample(past, 2), "outside the range is held") && ok;
    ok = expect(past.animation != nullptr && !past.animation->keep_awake,
                "outside the range does not wake") &&
         ok;
    ok =
        expect(!has_flag(scene.hero.dirty(), Dirty::Paint), "outside the range repaints nothing") &&
        ok;

    const double incremental = sampled(scene.at(50.0F), 2, "opacity");
    Scene cold("0 200px");
    ok = expect(incremental == sampled(cold.at(50.0F), 2, "opacity") && near(incremental, 0.25),
                "cold and incremental samples are identical") &&
         ok;

    // A changed range rebinds the running entry.
    (void)scene.at(300.0F);
    scene.restyle("200px 400px");
    ok = expect(near(sampled(scene.at(300.0F), 2, "opacity"), 0.5), "restyled range applies") && ok;
    ok = expect(scene.animations.active() == 1, "one entry after restyle") && ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = parse_tests() && ok;
    ok = mapping_tests() && ok;
    ok = pipeline_tests() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "animation_range: ok\n";
    return 0;
}

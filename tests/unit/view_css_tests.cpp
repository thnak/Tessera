// SPDX-License-Identifier: MIT
//
// Issue #1721 slice 3: CSS `animation-timeline: view()` flowing through the frame pipeline —
// per-subject cover progress against the nearest scrollable ancestor (nested scroller wins),
// the viewport fallback with no scrollable ancestor, and restyle rebind view<->scroll<->none.
// The removal/parked/retained-tick half lives in view_css_lifecycle_tests.cpp; the shared
// harness is in view_css_test_support.hpp. Deterministic: scripted offsets/geometry only.

#include "view_css_test_support.hpp"

using namespace view_css_support;

bool ancestor_scrub_tests() {
    bool ok = true;
    Node root(1);
    root.set_bounds({0, 0, 200, 100});
    root.set_scrollable_y(true);
    root.set_content_size(200.0F, 600.0F);
    Node& hero = root.add_child(std::make_unique<Node>(2));
    hero.set_bounds({0, 200, 50, 50});

    StubStyles styles;
    styles.set(2, view_style("view()"));

    ManualClock clock;
    RuntimeLoop loop(clock);
    AnimationRuntime animations;
    DamageAccumulator damage(DamageConfig{Extent2D{200, 200}, 8});
    DamageTracker tracker;
    DirtyPass dirty;
    FramePipeline pipeline(animations, loop, tracker, damage, dirty);
    const std::vector<KeyframeBlock> blocks = {rise_block()};
    pipeline.set_style_keyframes(&blocks);
    clear_tree(root);

    hero.mark_dirty(Dirty::Style);
    FrameTick tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    ok = expect(animations.active() == 1 && animations.entries()[0].timeline != nullptr &&
                    animations.entries()[0].timeline ==
                        pipeline.view_timeline_for(2, ScrollAxis::Y)->timeline(),
                "view() binds the per-node timeline") &&
         ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 0.0), "hero before entry samples 0") && ok;
    clear_tree(root);

    ok = expect(root.set_scroll_offset(0.0F, 125.0F), "scroll to 125 applies") && ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 25.0 / 150.0), "hero early-entry samples") && ok;
    ok = expect(tick.animation != nullptr && tick.animation->keep_awake,
                "moved view progress wakes") &&
         ok;
    clear_tree(root);

    // Settled repeat: held, no re-dirty, no wake from this entry (no time sibling here).
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 25.0 / 150.0), "settled view re-samples") && ok;
    ok = expect(held_sample(tick, 2), "settled view sample is held") && ok;
    ok = expect(!has_flag(hero.dirty(), Dirty::Paint) && !has_flag(hero.dirty(), Dirty::Render),
                "settled view does not re-dirty") &&
         ok;
    ok = expect(tick.animation != nullptr && !tick.animation->keep_awake,
                "settled view does not wake") &&
         ok;
    clear_tree(root);

    ok = expect(root.set_scroll_offset(0.0F, 250.0F), "scroll to 250 applies") && ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 1.0), "hero at exit end samples 1") && ok;
    clear_tree(root);
    ok = expect(root.set_scroll_offset(0.0F, 200.0F), "scrub back applies") && ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 100.0 / 150.0), "scrub back samples 2/3") && ok;
    return ok;
}

// A clock-driven animation gets no view timelines: a pair is synced on every frame, so one per
// node of a sheet with any `@keyframes` made every frame walk and sync the whole tree.
bool clock_animation_takes_no_pair_tests() {
    Node root(1);
    Node& spinner = root.add_child(std::make_unique<Node>(2));
    static_cast<void>(root.add_child(std::make_unique<Node>(3)));

    StubStyles styles;
    styles.set(2, view_style("none"));

    ManualClock clock;
    RuntimeLoop loop(clock);
    AnimationRuntime animations;
    DamageAccumulator damage(DamageConfig{Extent2D{200, 200}, 8});
    DamageTracker tracker;
    DirtyPass dirty;
    FramePipeline pipeline(animations, loop, tracker, damage, dirty);
    const std::vector<KeyframeBlock> blocks = {rise_block()};
    pipeline.set_style_keyframes(&blocks);
    clear_tree(root);

    spinner.mark_dirty(Dirty::Style);
    const FrameTick tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    bool ok = expect(animations.active() == 1, "clock entry started");
    for (const std::uint64_t id : {1U, 2U, 3U}) {
        ok = expect(pipeline.view_timeline_for(id, ScrollAxis::Y) == nullptr,
                    "no view() spec, no view timeline") &&
             ok;
    }
    return ok;
}

// Nested scroller wins over the root scroller: inner viewport [off, off+80], subject 40 tall
// at inner-content y=100. Root offset moves must NOT move the inner subject's progress.
bool nested_scroller_wins_tests() {
    bool ok = true;
    Node root(1);
    root.set_bounds({0, 0, 200, 100});
    root.set_scrollable_y(true);
    root.set_content_size(200.0F, 600.0F);
    Node& inner = root.add_child(std::make_unique<Node>(2));
    inner.set_bounds({0, 10, 200, 80}); // height 80 scrollport (bounds height)
    inner.set_scrollable_y(true);
    inner.set_content_size(200.0F, 340.0F);
    Node& subject = inner.add_child(std::make_unique<Node>(3));
    subject.set_bounds({0, 100, 50, 40});

    StubStyles styles;
    styles.set(3, view_style("view()"));

    ManualClock clock;
    RuntimeLoop loop(clock);
    AnimationRuntime animations;
    DamageAccumulator damage(DamageConfig{Extent2D{200, 200}, 8});
    DamageTracker tracker;
    DirtyPass dirty;
    FramePipeline pipeline(animations, loop, tracker, damage, dirty);
    const std::vector<KeyframeBlock> blocks = {rise_block()};
    pipeline.set_style_keyframes(&blocks);
    clear_tree(root);

    subject.mark_dirty(Dirty::Style);
    FrameTick tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    ok = expect(animations.active() == 1, "nested view entry started") && ok;
    tick = pipeline.tick(root, 0.016);
    // Inner offset 0: subject start 100, scrollport [0,80] -> before A -> 0.
    ok = expect(near(sampled(tick, 3, "opacity"), 0.0), "nested: before inner entry is 0") && ok;
    clear_tree(root);

    // Root scroller moves a lot; the inner subject must not care.
    ok = expect(root.set_scroll_offset(0.0F, 400.0F), "root scroll applies") && ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 3, "opacity"), 0.0),
                "root scroll does not move nested progress") &&
         ok;
    clear_tree(root);

    // Inner offset 80: scrollport [80,160], subject [100,140]: travelled (160-100)/120 = 0.5.
    ok = expect(inner.set_scroll_offset(0.0F, 80.0F), "inner scroll applies") && ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 3, "opacity"), 0.5), "inner scroll scrubs to midpoint") && ok;
    return ok;
}

// No scrollable ancestor: the root box is the viewport. Root 200 tall, subject 40 tall at
// y=160 (world): subject [160,200], viewport [0,200] -> cover (200-160)/240 = 1/6.
// Moving the subject's box to y=0 (fully at the start edge) -> D passed -> 1.
bool viewport_fallback_tests() {
    bool ok = true;
    Node root(1);
    root.set_bounds({0, 0, 200, 200});
    Node& subject = root.add_child(std::make_unique<Node>(2));
    subject.set_bounds({0, 160, 50, 40});

    StubStyles styles;
    styles.set(2, view_style("view()"));

    ManualClock clock;
    RuntimeLoop loop(clock);
    AnimationRuntime animations;
    DamageAccumulator damage(DamageConfig{Extent2D{200, 200}, 8});
    DamageTracker tracker;
    DirtyPass dirty;
    FramePipeline pipeline(animations, loop, tracker, damage, dirty);
    const std::vector<KeyframeBlock> blocks = {rise_block()};
    pipeline.set_style_keyframes(&blocks);
    clear_tree(root);

    subject.mark_dirty(Dirty::Style);
    FrameTick tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    ok = expect(animations.active() == 1, "viewport-fallback entry started") && ok;
    tick = pipeline.tick(root, 0.016);
    ok =
        expect(near(sampled(tick, 2, "opacity"), 40.0 / 240.0), "viewport-relative progress") && ok;
    clear_tree(root);

    subject.set_bounds({0, 200, 50, 40}); // just past the far edge: A reached -> 0... start==end
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 0.0), "subject at far edge samples 0") && ok;
    subject.set_bounds({0, -40, 50, 40}); // fully past the start edge -> D -> 1
    clear_tree(root);
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 1.0), "subject past near edge samples 1") && ok;
    return ok;
}

// Restyle rebind cycles view -> scroll -> none -> view on one name; each bind samples from its
// own source on the next tick.
bool rebind_tests() {
    bool ok = true;
    Node root(1);
    root.set_bounds({0, 0, 200, 100});
    root.set_scrollable_y(true);
    root.set_content_size(200.0F, 600.0F);
    Node& subject = root.add_child(std::make_unique<Node>(2));
    subject.set_bounds({0, 200, 50, 50});

    StubStyles styles;
    styles.set(2, view_style("view()"));

    ManualClock clock;
    RuntimeLoop loop(clock);
    AnimationRuntime animations;
    DamageAccumulator damage(DamageConfig{Extent2D{200, 200}, 8});
    DamageTracker tracker;
    DirtyPass dirty;
    FramePipeline pipeline(animations, loop, tracker, damage, dirty);
    const std::vector<KeyframeBlock> blocks = {rise_block()};
    pipeline.set_style_keyframes(&blocks);
    clear_tree(root);

    ok = expect(root.set_scroll_offset(0.0F, 250.0F), "half scroll applies") && ok;
    subject.mark_dirty(Dirty::Style);
    FrameTick tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    const auto* view_timeline = pipeline.view_timeline_for(2, ScrollAxis::Y);
    ok = expect(animations.active() == 1 && view_timeline != nullptr &&
                    animations.entries()[0].timeline == view_timeline->timeline(),
                "binds view first") &&
         ok;
    const auto view_id = animations.entries()[0].id;
    tick = pipeline.tick(root, 0.016);
    // View progress at offset 250: (350-200)/150 = 1.
    ok = expect(near(sampled(tick, 2, "opacity"), 1.0), "view binds samples progress 1") && ok;
    clear_tree(root);

    // -> scroll(): root progress at 250/500 = 0.5, different timeline object, restarted.
    styles.set(2, view_style("scroll()"));
    subject.mark_dirty(Dirty::Style);
    tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    ok = expect(animations.active() == 1 &&
                    animations.entries()[0].timeline ==
                        &pipeline.root_scroll_timeline(ScrollAxis::Y) &&
                    animations.entries()[0].id != view_id,
                "rebinds view -> scroll (restarted)") &&
         ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 0.5), "scroll binds samples 0.5") && ok;
    clear_tree(root);

    // -> none: clock-driven, restarted again.
    styles.set(2, view_style("none"));
    subject.mark_dirty(Dirty::Style);
    tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    ok = expect(animations.active() == 1 && animations.entries()[0].timeline == nullptr,
                "rebinds scroll -> none (clock)") &&
         ok;
    tick = pipeline.tick(root, 0.25);
    ok = expect(near(sampled(tick, 2, "opacity"), 0.25), "clock run samples dt") && ok;
    clear_tree(root);

    // -> view(x): binds the X axis of the SAME pair storage, restarted once more.
    styles.set(2, view_style("view(x)"));
    subject.mark_dirty(Dirty::Style);
    tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    ok = expect(animations.active() == 1 &&
                    animations.entries()[0].timeline ==
                        pipeline.view_timeline_for(2, ScrollAxis::X)->timeline(),
                "rebinds none -> view(x)") &&
         ok;
    return ok;
}

// Removal mid-scrub: removing the subject stops its entry before its pair is pruned (no
// dangling borrow), and a parked (hidden) subject freezes with a held sample.

int main() {
    bool ok = true;
    ok = ancestor_scrub_tests() && ok;
    ok = nested_scroller_wins_tests() && ok;
    ok = viewport_fallback_tests() && ok;
    ok = clock_animation_takes_no_pair_tests() && ok;
    ok = rebind_tests() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "view_css: ok\n";
    return 0;
}

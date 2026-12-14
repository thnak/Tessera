// SPDX-License-Identifier: MIT
//
// Issue #1721 slice 3: CSS `animation-timeline: view()` flowing through the frame pipeline —
// per-subject cover progress against the nearest scrollable ancestor (nested scroller wins),
// the viewport fallback with no scrollable ancestor, restyle rebind view<->scroll<->none,
// settled-no-wake/held discipline, node removal mid-scrub (stop-before-prune, no dangling),
// parked-subject freeze, and a 0-allocation retained tick over a scroll storm. Deterministic:
// scripted offsets and geometry only, no wall clock.

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete" // replaced operator new/delete pair below
#endif

#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/scroll_timeline.hpp"
#include "tessera/ui/animation/view_timeline.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/cascade.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <new>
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
using tessera::ui::animation::ScrollAxis;
using tessera::ui::animation::ViewPhase;
using tessera::ui::frame::FramePipeline;
using tessera::ui::frame::FrameTick;
using tessera::ui::layout::DamageTracker;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::Declaration;
using tessera::ui::style::KeyframeBlock;
using tessera::ui::style::KeyframeStep;

std::size_t g_allocation_count = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "view_css: " << message << "\n";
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

ComputedStyle view_style(const char* timeline) {
    return styled({{"animation-name", "scrub"},
                   {"animation-duration", "1s"},
                   {"animation-timing-function", "linear"},
                   {"animation-fill-mode", "both"},
                   {"animation-timeline", timeline}});
}

// The gallery-shaped fixture from the brief's acceptance: a hero scrubbed by view progress.
// Root scroller 200x100 viewport (content 600 tall); hero 50 tall at content y=200.
// Cover travel = 100+50 = 150; at offset 0 the hero start (200) is past the scrollport end
// (100) -> progress 0. Offset 125: scrollport [125,225], hero [200,250]: travelled 25/150.
// Offset 250: scrollport [250,350] wait hero end 250 == scrollport start -> progress 1.
// (250+100-200)/150 = 1. Scrub back to 200 -> (300-200)/150 = 2/3.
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
bool removal_and_parked_tests() {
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

    subject.mark_dirty(Dirty::Style);
    FrameTick tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    ok = expect(animations.active() == 1, "removal fixture entry started") && ok;
    ok = expect(root.set_scroll_offset(0.0F, 200.0F), "scroll applies") && ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 100.0 / 150.0), "mid-scrub sample") && ok;
    clear_tree(root);
    const double frozen_progress = pipeline.view_timeline_for(2, ScrollAxis::Y) != nullptr
                                       ? pipeline.view_timeline_for(2, ScrollAxis::Y)->progress()
                                       : -1.0;
    ok = expect(near(frozen_progress, 100.0 / 150.0), "mid-scrub progress stored") && ok;

    // Parked: hide the subject (visibility), scroll elsewhere — progress must freeze and the
    // sample stay held while the scroller moves.
    subject.set_style_hidden(true);
    ok = expect(root.set_scroll_offset(0.0F, 400.0F), "scroll while parked applies") && ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(tick.animation != nullptr && !tick.animation->keep_awake,
                "parked subject does not wake on scroll") &&
         ok;
    ok = expect(near(pipeline.view_timeline_for(2, ScrollAxis::Y)->progress(), frozen_progress),
                "parked progress frozen") &&
         ok;
    subject.set_style_hidden(false);
    clear_tree(root);

    // Removal: the next tick stops the entry and prunes the pair; no entry may keep borrowing.
    auto removed = root.remove_child(subject);
    ok = expect(removed != nullptr, "subject removed") && ok;
    tick = pipeline.tick(root, 0.016);
    ok = expect(animations.active() == 0, "removal stops the entry") && ok;
    ok = expect(pipeline.view_timeline_for(2, ScrollAxis::Y) == nullptr,
                "removal prunes the pair") &&
         ok;
    // And the runtime must be safely tickable afterwards (no dangling timeline pointer).
    tick = pipeline.tick(root, 0.016);
    ok = expect(animations.active() == 0, "post-removal tick is clean") && ok;
    return ok;
}

// 0-allocation retained tick over a scroll storm (mirror of scroll_timeline_wake): after
// warm-up, moving the scroller and ticking the pipeline allocates nothing.
bool retained_tick_alloc_tests() {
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

    subject.mark_dirty(Dirty::Style);
    FrameTick tick = pipeline.tick(root, 0.016);
    (void)pipeline.sync_style(root, styles, tick, true);
    // Warm every retained buffer the storm touches, including a mid-progress sample (whose
    // formatted value is wider than the endpoints') and a finish_frame, before counting.
    (void)root.set_scroll_offset(0.0F, 200.0F);
    tick = pipeline.tick(root, 0.016);
    (void)pipeline.finish_frame(root);
    tick = pipeline.tick(root, 0.016);
    (void)pipeline.finish_frame(root);
    clear_tree(root);

    // One full storm pass first (warm-up): every retained buffer in the tick path grows here,
    // including the view pair's one-time resolution and the damage scratch at new offsets.
    for (float offset = 0.0F; offset <= 500.0F; offset += 25.0F) {
        (void)root.set_scroll_offset(0.0F, offset);
        tick = pipeline.tick(root, 0.016);
        (void)pipeline.finish_frame(root);
        clear_tree(root);
    }
    const std::size_t before = g_allocation_count;
    for (int step = 0; step < 8; ++step) {
    }
    tick = pipeline.tick(root, 0.016);
    ok = expect(g_allocation_count == before,
                "retained view tick over a scroll storm allocates nothing") &&
         ok;
    if (g_allocation_count != before) {
        tessera::testing::err() << "view_css: " << (g_allocation_count - before)
                                << " allocations in retained tick\n";
    }
    ok = expect(g_allocation_count == before, "counted storm allocates nothing") && ok;
    (void)root.set_scroll_offset(0.0F, 500.0F);
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 1.0), "storm end samples end value") && ok;
    return ok;
}

} // namespace

void* operator new(std::size_t size) {
    ++g_allocation_count;
    if (void* const memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc();
}
void* operator new(std::size_t size, std::align_val_t alignment) {
    ++g_allocation_count;
    return tessera::detail::aligned_allocate(size, alignment);
}
void operator delete(void* pointer, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}
void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}
void* operator new[](std::size_t size) {
    return ::operator new(size);
}
void operator delete(void* memory) noexcept {
    std::free(memory);
}
void operator delete[](void* memory) noexcept {
    std::free(memory);
}
void operator delete(void* memory, std::size_t) noexcept {
    std::free(memory);
}
void operator delete[](void* memory, std::size_t) noexcept {
    std::free(memory);
}

int main() {
    bool ok = true;
    ok = ancestor_scrub_tests() && ok;
    ok = nested_scroller_wins_tests() && ok;
    ok = viewport_fallback_tests() && ok;
    ok = rebind_tests() && ok;
    ok = removal_and_parked_tests() && ok;
    ok = retained_tick_alloc_tests() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "view_css: ok\n";
    return 0;
}

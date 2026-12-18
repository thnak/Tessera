// SPDX-License-Identifier: MIT
//
// Issue #1721 slice 3 (second half): view() node-removal stop-before-prune, parked-subject
// freeze, and the 0-allocation retained tick over a scroll storm. Split from
// view_css_tests.cpp at the source-size limit; shared harness in view_css_test_support.hpp.

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete" // replaced operator new/delete pair below
#endif

#include "view_css_test_support.hpp"

#include <cstddef>
#include <cstdlib>
#include <new>

using namespace view_css_support;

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
    const std::size_t before = allocation_count();
    for (int step = 0; step < 8; ++step) {
    }
    tick = pipeline.tick(root, 0.016);
    ok = expect(allocation_count() == before,
                "retained view tick over a scroll storm allocates nothing") &&
         ok;
    if (allocation_count() != before) {
        tessera::testing::err() << "view_css: " << (allocation_count() - before)
                                << " allocations in retained tick\n";
    }
    ok = expect(allocation_count() == before, "counted storm allocates nothing") && ok;
    (void)root.set_scroll_offset(0.0F, 500.0F);
    tick = pipeline.tick(root, 0.016);
    ok = expect(near(sampled(tick, 2, "opacity"), 1.0), "storm end samples end value") && ok;
    return ok;
}

void* operator new(std::size_t size) {
    ++allocation_count();
    if (void* const memory = std::malloc(size == 0 ? 1 : size)) {
        return memory;
    }
    throw std::bad_alloc();
}
void* operator new(std::size_t size, std::align_val_t alignment) {
    ++allocation_count();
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

// The nothrow forms are replaced too: libstdc++'s std::stable_sort takes its scratch buffer from
// `new (std::nothrow)`. Left to the default, that buffer comes from the sanitizer's allocator and
// is released by the malloc/free delete above, an alloc-dealloc mismatch under ASan (issue #1891).
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(size);
    } catch (...) {
        return nullptr;
    }
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    try {
        return ::operator new(size);
    } catch (...) {
        return nullptr;
    }
}

int main() {
    bool ok = true;
    ok = removal_and_parked_tests() && ok;
    ok = retained_tick_alloc_tests() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "view_css_lifecycle: ok\n";
    return 0;
}

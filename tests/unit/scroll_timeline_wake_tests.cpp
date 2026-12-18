// SPDX-License-Identifier: MIT
//
// Issue #1721, slice 1 (continued): the wake and retained-allocation behaviour of a
// scroll-timeline-bound animation runtime entry (docs/design/animation-runtime/ section 18):
// the wake rule (a settled offset lets the pacer idle, a time-driven sibling keeps the loop
// awake), play-state winning over progress while paused, the unusable-`dt` wake, and a
// 0-allocation retained scrub tick. The global operator new/delete pair is replaced (the repo's
// allocation-counting pattern, as in tests/unit/animation_symbol_tests.cpp) so the retained scrub
// tick is proven allocation-free.
//
// GCC at -O3 inlines the replaced operator new/delete pair into containers and then flags the
// free() inside our operator delete; the pair is intentionally malloc/free.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/scroll_timeline.hpp"

#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <new>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using tessera::ui::animation::AnimationId;
using tessera::ui::animation::AnimationInput;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::animation::AnimationTickResult;
using tessera::ui::animation::Direction;
using tessera::ui::animation::KeyframeTiming;
using tessera::ui::animation::sample_keyframes;
using tessera::ui::animation::ScrollTimeline;
using tessera::ui::style::Declaration;
using tessera::ui::style::KeyframeBlock;
using tessera::ui::style::KeyframeStep;

std::size_t g_allocation_count = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "scroll_timeline_wake: " << message << "\n";
    }
    return condition;
}

bool near(double lhs, double rhs, double tolerance = 0.001) {
    return std::abs(lhs - rhs) <= tolerance;
}

Declaration declaration(std::string property, std::string value) {
    return Declaration{std::move(property), std::move(value), false, 0};
}

KeyframeStep step(double offset, std::string property, std::string value) {
    return KeyframeStep{offset, {declaration(std::move(property), std::move(value))}};
}

KeyframeBlock rise_block() {
    KeyframeBlock block;
    block.name = "scrub";
    block.steps.push_back(step(0.0, "opacity", "0"));
    block.steps.push_back(step(100.0, "opacity", "1"));
    return block;
}

const std::string* value_of(const std::vector<Declaration>& declarations,
                            std::string_view property) {
    for (const Declaration& declaration : declarations) {
        if (declaration.property == property) {
            return &declaration.value;
        }
    }
    return nullptr;
}

// The numeric value of `property` in a tick's first sample; -1 when absent.
double sampled(const AnimationTickResult& result, std::string_view property) {
    if (result.samples.empty()) {
        return -1.0;
    }
    const std::string* found = value_of(result.samples[0].declarations, property);
    return found == nullptr ? -1.0 : std::stod(*found);
}

// Sample equality between a runtime tick and `sample_keyframes` at the same elapsed time.
bool matches_direct(const AnimationTickResult& result, const KeyframeBlock& block,
                    const KeyframeTiming& timing, double elapsed) {
    const std::vector<Declaration> direct = sample_keyframes(block, timing, elapsed);
    if (result.samples.empty() || direct.size() != result.samples[0].declarations.size()) {
        return false;
    }
    for (std::size_t i = 0; i < direct.size(); ++i) {
        if (direct[i].property != result.samples[0].declarations[i].property ||
            direct[i].value != result.samples[0].declarations[i].value) {
            return false;
        }
    }
    return true;
}

// Play-state wins: progress changes while paused are ignored (frozen value, no wake); resume
// jumps straight to the current progress.
bool paused_scrub_tests() {
    bool ok = true;
    ScrollTimeline timeline;
    timeline.set_axis_metrics(0.0F, 100.0F, 600.0F);
    AnimationRuntime runtime;
    KeyframeTiming timing;
    timing.duration = 1.0;
    AnimationInput input;
    input.target = 7;
    input.keyframes = rise_block();
    input.timing = timing;
    input.timeline = &timeline;
    const AnimationId id = runtime.start(input);
    (void)runtime.tick(0.016); // derive progress 0

    ok = expect(runtime.pause(id), "pause the scroll entry") && ok;
    timeline.set_axis_metrics(250.0F, 100.0F, 600.0F); // progress 0.5 while paused
    const AnimationTickResult frozen_tick = runtime.tick(0.016);
    ok = expect(near(sampled(frozen_tick, "opacity"), 0.0),
                "paused scroll entry ignores progress changes") &&
         ok;
    ok = expect(!frozen_tick.keep_awake, "paused scroll entry does not wake on progress") && ok;

    ok = expect(runtime.resume(id), "resume the scroll entry") && ok;
    const AnimationTickResult resumed = runtime.tick(0.016);
    ok = expect(near(sampled(resumed, "opacity"), 0.5), "resume jumps to the current progress") &&
         ok;
    ok = expect(resumed.keep_awake, "resume tick wakes on the un-sampled progress") && ok;
    return ok;
}

// Finite iterations span the whole progress (with an alternate-direction flip in iteration 2),
// and a time-driven sibling keeps its own wake rule next to a settled scrub entry.
bool iterations_wake_mix_tests() {
    bool ok = true;
    ScrollTimeline timeline;
    timeline.set_axis_metrics(375.0F, 100.0F, 600.0F); // progress 0.75
    AnimationRuntime runtime;
    KeyframeTiming timing;
    timing.duration = 1.0;
    timing.iterations = 2.0;
    timing.direction = Direction::Alternate;
    AnimationInput scroll_input;
    scroll_input.target = 1;
    scroll_input.keyframes = rise_block();
    scroll_input.timing = timing;
    scroll_input.timeline = &timeline;
    const AnimationId scroll_id = runtime.start(scroll_input);

    // p = 0.75 over 2 iterations is elapsed 1.5: halfway through iteration 2, which alternate
    // runs backwards, so the value is the midpoint again (1 - 0.5).
    const AnimationTickResult mid = runtime.tick(0.016);
    ok = expect(matches_direct(mid, scroll_input.keyframes, timing, 1.5),
                "p spans both iterations (elapsed = p * duration * iterations)") &&
         ok;
    ok = expect(near(sampled(mid, "opacity"), 0.5), "alternate iteration 2 flips at 0.75") && ok;
    ok = expect(!mid.keep_awake, "entry stamped at the sampled epoch does not wake") && ok;

    // A clock-driven sibling keeps the original wake rule while the scrub entry has settled.
    KeyframeTiming clock_timing;
    clock_timing.duration = 10.0;
    AnimationInput clock_input;
    clock_input.target = 2;
    clock_input.keyframes = rise_block();
    clock_input.timing = clock_timing;
    const AnimationId clock_id = runtime.start(clock_input);
    const AnimationTickResult with_clock = runtime.tick(0.016);
    ok = expect(with_clock.keep_awake, "time-driven sibling keeps awake beside a settled scrub") &&
         ok;
    runtime.stop(scroll_id);
    runtime.stop(clock_id);
    const AnimationTickResult drained = runtime.tick(0.016);
    ok = expect(!drained.keep_awake, "no entries: no wake") && ok;
    return ok;
}

// An unusable `dt` derives nothing, but the wake still answers from the epochs: a scrub entry
// wakes when the timeline's current epoch is ahead of the sampled one, and stays quiet both
// when settled and after a moved derive with no further motion.
bool invalid_dt_wake_tests() {
    bool ok = true;
    ScrollTimeline timeline;
    timeline.set_axis_metrics(0.0F, 100.0F, 600.0F);
    AnimationRuntime runtime;
    KeyframeTiming timing;
    timing.duration = 1.0;
    AnimationInput input;
    input.target = 12;
    input.keyframes = rise_block();
    input.timing = timing;
    input.timeline = &timeline;
    runtime.start(input);
    (void)runtime.tick(0.016); // derive progress 0 (stamps equal: settled)
    const AnimationTickResult settled_invalid = runtime.tick(-1.0);
    ok =
        expect(!settled_invalid.keep_awake, "invalid dt with settled progress does not wake") && ok;

    timeline.set_axis_metrics(250.0F, 100.0F, 600.0F); // progress 0.5 since the last derive
    const AnimationTickResult moved_invalid = runtime.tick(-1.0);
    ok = expect(moved_invalid.keep_awake,
                "invalid dt wakes on progress moved since the last sample") &&
         ok;

    const AnimationTickResult derived = runtime.tick(0.016); // samples the moved progress
    ok = expect(derived.keep_awake, "the deriving tick wakes") && ok;
    const AnimationTickResult settled_after = runtime.tick(-1.0);
    ok = expect(!settled_after.keep_awake, "invalid dt after a moved derive stays quiet") && ok;
    return ok;
}

// A warmed retained tick allocates nothing per scrub tick, moved or settled (the P3 discipline
// of runtime_tick.cpp, pinned for the new path).
bool retained_tick_alloc_tests() {
    bool ok = true;
    ScrollTimeline timeline;
    timeline.set_axis_metrics(0.0F, 100.0F, 600.0F);
    AnimationRuntime runtime;
    KeyframeTiming timing;
    timing.duration = 1.0;
    AnimationInput input;
    input.target = 11;
    input.keyframes = rise_block();
    input.timing = timing;
    input.timeline = &timeline;
    runtime.start(input);

    AnimationTickResult retained;
    runtime.tick_into(retained, 0.016); // warm-up: grow every retained buffer once
    // Warm the longer-value buffer too (a mid-run sample formats wider than the endpoints).
    timeline.set_axis_metrics(250.0F, 100.0F, 600.0F);
    runtime.tick_into(retained, 0.016);
    timeline.set_axis_metrics(166.0F, 100.0F, 600.0F);
    runtime.tick_into(retained, 0.016);

    const std::size_t before = g_allocation_count;
    for (int i = 0; i < 8; ++i) {
        // Alternate a moved scrub and a settled tick; both must stay allocation-free.
        timeline.set_axis_metrics(i % 2 == 0 ? 125.0F : 375.0F, 100.0F, 600.0F);
        runtime.tick_into(retained, 0.016);
        runtime.tick_into(retained, 0.016);
    }
    ok = expect(g_allocation_count == before,
                "retained scrub ticks allocate nothing after warm-up") &&
         ok;
    if (g_allocation_count != before) {
        tessera::testing::err() << "scroll_timeline: retained scrub allocations = "
                                << (g_allocation_count - before) << "\n";
    }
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
    ok = paused_scrub_tests() && ok;
    ok = iterations_wake_mix_tests() && ok;
    ok = invalid_dt_wake_tests() && ok;
    ok = retained_tick_alloc_tests() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "scroll_timeline_wake: ok\n";
    return 0;
}

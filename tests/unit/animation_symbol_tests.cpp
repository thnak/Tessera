// SPDX-License-Identifier: MIT
//
// ADR-120 slice 3: the by-name controls of the animation runtime take symbols, events carry ids and
// symbols, and the event queue never drops a terminal event. The global operator new/delete pair is
// replaced (as in tests/unit/appfw_observable_allocation.cpp) so the symbol controls are proven
// allocation-free.
//
// GCC at -O3 inlines the replaced operator new/delete pair into containers and then flags the
// free() inside our operator delete; the pair is intentionally malloc/free.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/runtime.hpp"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace {
std::size_t g_allocation_count = 0;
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

namespace {

using namespace tessera::ui::animation;
namespace style = tessera::ui::style;
using style::Declaration;
using style::KeyframeBlock;
using style::KeyframeStep;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "animation_symbol: " << message << "\n";
        ++failures;
    }
}

KeyframeBlock block(std::string name) {
    KeyframeBlock result;
    result.name = std::move(name);
    result.steps.push_back(KeyframeStep{0.0, {Declaration{"transform", "0", false, 0}}});
    result.steps.push_back(KeyframeStep{100.0, {Declaration{"transform", "1", false, 0}}});
    return result;
}

AnimationId start(AnimationRuntime& runtime, std::uint64_t target, std::string name,
                  double duration = 1.0, double iterations = 1.0, std::string property = {}) {
    AnimationInput input;
    input.target = target;
    input.keyframes = block(std::move(name));
    input.timing.duration = duration;
    input.timing.iterations = iterations;
    input.property = std::move(property);
    return runtime.start(std::move(input));
}

void test_symbol_controls_agree_with_strings() {
    AnimationRuntime runtime;
    (void)start(runtime, 1, "sym-fade");
    (void)start(runtime, 1, "sym-spin");
    const style::Symbol fade = style::symbols().find("sym-fade");
    expect(fade != style::Symbol::None, "start interned the keyframes name");

    expect(runtime.pause_target_name(1, fade) == 1, "pause by symbol");
    expect(runtime.target_name_state(1, fade).active == 1, "the state by symbol");
    expect(runtime.resume_target_name(1, std::string_view("sym-fade")) == 1, "resume by string");
    expect(runtime.restart_target_name(1, fade), "restart by symbol");
    expect(runtime.restart_target_name(1, std::string_view("sym-spin")), "restart by string");

    const std::size_t before = style::symbols().size();
    expect(runtime.pause_target_name(1, std::string_view("never-started")) == 0,
           "an unknown name matches nothing");
    expect(runtime.stop_target_property(1, std::string_view("never-a-property")) == 0,
           "an unknown property matches nothing");
    expect(style::symbols().size() == before, "and a lookup never interns it");
    expect(runtime.pause_target_name(1, style::Symbol::None) == 0, "None matches nothing");

    expect(runtime.stop_target_name(1, fade) == 1, "stop by symbol");
    expect(runtime.active() == 1, "the other animation runs");
}

void test_symbol_controls_allocate_nothing() {
    AnimationRuntime runtime;
    (void)start(runtime, 2, "alloc-fade");
    const style::Symbol fade = style::symbols().find("alloc-fade");
    const std::size_t before = g_allocation_count;
    std::size_t sink = 0;
    for (int i = 0; i < 1000; ++i) {
        sink += runtime.pause_target_name(2, fade);
        sink += runtime.resume_target_name(2, fade);
        sink += runtime.target_name_state(2, fade).active;
        sink += runtime.pause_target_name(2, std::string_view("alloc-fade"));
        sink += runtime.resume_target_name(2, std::string_view("alloc-fade"));
        sink += runtime.stop_target_property(2, std::string_view("not-started-property"));
    }
    expect(g_allocation_count == before, "the by-name controls allocate nothing");
    expect(sink != 0, "the loop ran");
}

void test_events_carry_symbols_and_ids() {
    AnimationRuntime runtime;
    std::vector<AnimationEvent> seen;
    runtime.add_event_listener([&](const AnimationEvent& e) { seen.push_back(e); });
    (void)start(runtime, 3, "ev-fade", 1.0);
    (void)runtime.tick(1.0);
    (void)runtime.dispatch_events();
    bool saw_end = false;
    for (const AnimationEvent& e : seen) {
        if (e.phase == AnimationPhase::End) {
            saw_end = true;
            expect(e.name_symbol == style::symbols().find("ev-fade"),
                   "the event carries the symbol");
            expect(e.name == "ev-fade", "and a view of its text");
            expect(e.property_id == style::PropertyId::Count, "an animation has no property id");
        }
    }
    expect(saw_end, "the end was reported");

    // A transition event names the property by id.
    AnimationInput input;
    input.target = 4;
    input.kind = AnimationKind::Transition;
    input.property = "opacity";
    input.keyframes = block("");
    input.timing.duration = 1.0;
    seen.clear();
    (void)runtime.start(std::move(input));
    (void)runtime.tick(1.0);
    (void)runtime.dispatch_events();
    bool transition_end = false;
    for (const AnimationEvent& e : seen) {
        if (e.target == 4 && e.phase == AnimationPhase::End) {
            transition_end = true;
            expect(e.property_id == style::property_id("opacity"), "the property id is numeric");
            expect(e.property == "opacity" && e.name == "opacity",
                   "a transition is named by its property");
        }
    }
    expect(transition_end, "the transition end was reported");
}

void test_the_queue_never_drops_a_terminal_event() {
    // 300 animations start and end inside one tick: 300 starts and 300 ends exceed the reservation
    // of 256, and none of them may be dropped.
    AnimationRuntime runtime;
    constexpr int kCount = 300;
    for (int i = 0; i < kCount; ++i) {
        (void)start(runtime, 100 + static_cast<std::uint64_t>(i), "burst", 0.5);
    }
    (void)runtime.tick(1.0);
    std::size_t starts = 0;
    std::size_t ends = 0;
    runtime.add_event_listener([&](const AnimationEvent& e) {
        starts += e.phase == AnimationPhase::Start ? 1 : 0;
        ends += e.phase == AnimationPhase::End ? 1 : 0;
    });
    expect(runtime.dispatch_events() == 2 * kCount, "every event was queued");
    expect(starts == kCount && ends == kCount, "every start and every end was delivered");
    expect(runtime.dropped_events() == 0, "nothing was dropped");
    expect(runtime.grown_events() > 0, "the queue grew past its reservation instead");

    // Cancels are terminal too.
    AnimationRuntime cancels;
    for (int i = 0; i < kCount; ++i) {
        (void)start(cancels, 1, "cancel-" + std::to_string(i), 10.0);
    }
    (void)cancels.tick(0.1);
    (void)cancels.stop_target(1);
    std::size_t cancelled = 0;
    cancels.add_event_listener(
        [&](const AnimationEvent& e) { cancelled += e.phase == AnimationPhase::Cancel ? 1 : 0; });
    (void)cancels.dispatch_events();
    expect(cancelled == kCount, "every cancel was delivered");
    expect(cancels.dropped_events() == 0, "no cancel was dropped");
}

void test_only_iterations_drop() {
    AnimationRuntime runtime;
    // Fill the queue to its reservation with starts.
    for (int i = 0; i < static_cast<int>(kMaxPendingAnimationEvents); ++i) {
        (void)start(runtime, 500 + static_cast<std::uint64_t>(i), "filler", 100.0);
    }
    (void)runtime.tick(0.001);
    expect(runtime.pending_events() == kMaxPendingAnimationEvents,
           "the queue is at its reservation");
    // A fast, endless animation emits an iteration at every boundary of a long step.
    (void)start(runtime, 9999, "ticker", 0.01, 1e9);
    (void)runtime.tick(1.0);
    expect(runtime.dropped_events() > 0, "iteration events past the reservation are dropped");
    std::size_t starts = 0;
    runtime.add_event_listener([&](const AnimationEvent& e) {
        starts += e.target == 9999 && e.phase == AnimationPhase::Start ? 1 : 0;
    });
    (void)runtime.dispatch_events();
    expect(starts == 1, "but the start of that animation was queued");
}

} // namespace

int main() {
    test_symbol_controls_agree_with_strings();
    test_symbol_controls_allocate_nothing();
    test_events_carry_symbols_and_ids();
    test_the_queue_never_drops_a_terminal_event();
    test_only_iterations_drop();
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "animation_symbol: ok\n";
    return 0;
}

// SPDX-License-Identifier: MIT
//
// ViewTransitionController start queueing: an interrupting start, starts coalesced in one tick and
// a start held while the earlier captures are still on the GPU. Split from
// view_transition_tests.cpp.

#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/view_transition.hpp"

#include <cmath>
#include <cstdint>
#include <vector>

namespace {

using namespace tessera::ui::animation;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "view_transition_queue: " << message << "\n";
        ++failures;
    }
}

bool near(float lhs, float rhs, float eps = 0.01f) {
    return std::abs(lhs - rhs) <= eps;
}

struct FakeTextures final : ViewTransitionTextures {
    bool allow = true;
    int live = 0;
    int acquired = 0;
    std::uint32_t last_w = 0;
    std::uint32_t last_h = 0;
    bool acquire(std::uint32_t w, std::uint32_t h) override {
        if (!allow) {
            return false;
        }
        ++live;
        ++acquired;
        last_w = w;
        last_h = h;
        return true;
    }
    void release() override {
        --live;
    }
};

ViewTransitionEnvironment window() {
    ViewTransitionEnvironment env;
    env.width = 800.0f;
    env.height = 600.0f;
    return env;
}

ViewTransitionSpec linear_spec(ViewTransitionEffect effect, float ms = 200.0f) {
    ViewTransitionSpec spec;
    spec.effect = effect;
    spec.duration_ms = ms;
    spec.easing = Easing{};
    return spec;
}

void interruption() {
    FakeTextures textures;
    ViewTransitionController vt(&textures);
    vt.set_environment(window());
    auto first = vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
    vt.tick(0.0);
    vt.tick(0.1);
    int order = 0;
    int second_ran = 0;
    auto second = vt.start([&] { second_ran = ++order; }, linear_spec(ViewTransitionEffect::Slide));
    vt.tick(0.1);
    expect(first.finished.resolved() &&
               first.finished.reason() == ViewTransitionSkipReason::Interrupted,
           "interrupted transition finishes at once");
    expect(second_ran == 1 && vt.old_image_is_composed_output(),
           "old image is the composed output");
    expect(vt.state() == ViewTransitionState::Composing && second.ready.resolved(),
           "new transition composes");
    expect(textures.live == 1 && textures.acquired == 2, "textures are re-acquired, none leaked");
    expect(near(vt.pseudo_tree().vars.progress, 0.0f),
           "interrupting transition restarts at progress 0");
    expect(vt.transition_counter() == 2, "counter counts started transitions");
}

void same_tick_starts_coalesce() {
    ViewTransitionController vt;
    vt.set_environment(window());
    std::vector<int> order;
    auto a = vt.start([&] { order.push_back(1); }, linear_spec(ViewTransitionEffect::Crossfade));
    auto b = vt.start([&] { order.push_back(2); }, linear_spec(ViewTransitionEffect::Slide));
    vt.tick(0.0);
    expect(order.size() == 2 && order[0] == 1 && order[1] == 2, "updates run in call order");
    expect(vt.transition_counter() == 1, "one transition for the tick");
    expect(vt.pseudo_tree().old_image.translate_x == 0.0f &&
               vt.pseudo_tree().new_image.translate_x > 0.0f,
           "last call's effect is used");
    expect(a.ready.resolved() && b.ready.resolved() && !a.finished.resolved(),
           "all handles share the transition");
    vt.tick(1.0);
    vt.tick(1.016);
    expect(a.finished.resolved() && b.finished.resolved(), "all handles finish together");
}

void capture_busy_holds_a_queued_start() {
    ViewTransitionController vt;
    vt.set_environment(window());
    int ran = 0;
    vt.set_capture_busy(true);
    auto handle = vt.start([&] { ++ran; }, linear_spec(ViewTransitionEffect::Crossfade));
    vt.tick(0.0);
    vt.tick(0.016);
    expect(ran == 0, "a start waits while the earlier captures are on the GPU");
    expect(vt.needs_tick() && vt.has_pending(), "the queued start keeps the loop ticking");
    expect(vt.state() == ViewTransitionState::Idle, "nothing composes while busy");
    vt.set_capture_busy(false);
    vt.tick(0.032);
    expect(ran == 1, "the update runs once the captures finished");
    expect(vt.state() == ViewTransitionState::Composing, "the held transition then composes");
    vt.tick(1.0);
    vt.tick(1.016);
    expect(handle.finished.resolved(), "and finishes");
}

} // namespace

int main() {
    interruption();
    same_tick_starts_coalesce();
    capture_busy_holds_a_queued_start();
    return failures == 0 ? 0 : 1;
}

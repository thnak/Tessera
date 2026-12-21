// SPDX-License-Identifier: MIT

#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/view_transition.hpp"

#include <cmath>
#include <stdexcept>
#include <vector>

namespace {

using namespace tessera::ui::animation;
using tessera::runtime::ManualClock;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "view_transition: " << message << "\n";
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

void lifecycle_and_progress() {
    FakeTextures textures;
    ViewTransitionController vt(&textures);
    vt.set_environment(window());
    ManualClock clock;
    int applied = 0;
    ViewTransitionState seen = ViewTransitionState::Idle;
    bool suppressed = false;
    auto handle = vt.start(
        [&] {
            ++applied;
            seen = vt.state();
            suppressed = vt.suppress_style_transitions();
        },
        linear_spec(ViewTransitionEffect::Crossfade));
    expect(applied == 0, "update waits for the tick boundary");
    expect(vt.needs_tick(), "queued transition needs a tick");
    vt.tick(clock.now_seconds());
    expect(applied == 1, "update ran once");
    expect(seen == ViewTransitionState::Updating, "update runs in Updating");
    expect(suppressed && !vt.suppress_style_transitions(),
           "style transitions suppressed only during the update");
    expect(vt.state() == ViewTransitionState::Composing, "composing after update");
    expect(handle.ready.resolved() && !handle.finished.resolved(),
           "ready resolves, finished waits");
    expect(textures.live == 1 && textures.last_w == 800 && textures.last_h == 600,
           "textures acquired at window size");
    expect(vt.full_damage(), "composed frame damages the window");
    expect(near(vt.pseudo_tree().vars.progress, 0.0f), "progress 0 at start");
    expect(near(vt.pseudo_tree().old_image.opacity, 1.0f) &&
               near(vt.pseudo_tree().new_image.opacity, 0.0f),
           "crossfade starts on the old image");

    clock.advance(0.1);
    vt.tick(clock.now_seconds());
    expect(near(vt.pseudo_tree().vars.progress, 0.5f), "linear progress 0.5 at half duration");
    expect(near(vt.pseudo_tree().old_image.opacity, 0.5f) &&
               near(vt.pseudo_tree().new_image.opacity, 0.5f),
           "crossfade midpoint");

    clock.advance(0.3);
    vt.tick(clock.now_seconds());
    expect(near(vt.pseudo_tree().vars.progress, 1.0f), "progress clamps to 1");
    expect(vt.state() == ViewTransitionState::Composing && !handle.finished.resolved(),
           "last frame composed, not finished yet");
    clock.advance(0.016);
    vt.tick(clock.now_seconds());
    expect(vt.state() == ViewTransitionState::Idle && handle.finished.resolved(),
           "finished after last frame");
    expect(handle.finished.reason() == ViewTransitionSkipReason::None,
           "normal finish has no skip reason");
    expect(vt.last_outcome() == ViewTransitionOutcome::Finished, "outcome finished");
    expect(textures.live == 0, "textures released");
    expect(!vt.full_damage() && !vt.needs_tick() && !vt.pseudo_tree().present,
           "idle afterwards: no damage, no ticks");
    expect(vt.composed_frames() == 3, "three composed frames");
}

void easing_default_is_ease_in_out() {
    ViewTransitionController vt;
    vt.set_environment(window());
    ViewTransitionSpec spec;
    spec.duration_ms = 200.0f;
    vt.start({}, spec);
    vt.tick(0.0);
    vt.tick(0.05);
    expect(vt.pseudo_tree().vars.progress < 0.25f,
           "ease-in-out is slower than linear at 25 percent");
    vt.tick(0.1);
    expect(near(vt.pseudo_tree().vars.progress, 0.5f), "ease-in-out is 0.5 at the midpoint");
}

void built_in_effects() {
    ResolvedViewTransition r;
    r.origin_x = 0.0f;
    r.origin_y = 0.0f;
    r.width = 300.0f;
    r.height = 400.0f;
    r.duration_ms = 100.0f;
    r.effect = ViewTransitionEffect::CircleReveal;
    auto tree = sample_view_transition_tree(r, 0.5f);
    expect(near(tree.vars.r, 500.0f), "--vt-r is the distance to the farthest corner (3-4-5)");
    expect(tree.new_image.clip == ViewTransitionClipKind::Circle &&
               near(tree.new_image.circle_r, 250.0f),
           "circle radius grows with progress");
    expect(near(view_transition_radius(150.0f, 200.0f, 300.0f, 400.0f), 250.0f),
           "centered origin radius");

    r.effect = ViewTransitionEffect::Wipe;
    r.wipe_direction = WipeDirection::Left;
    tree = sample_view_transition_tree(r, 0.25f);
    expect(tree.new_image.clip == ViewTransitionClipKind::Inset &&
               near(tree.new_image.inset_left, 225.0f),
           "wipe left hides the left part");
    r.wipe_direction = WipeDirection::Down;
    tree = sample_view_transition_tree(r, 0.25f);
    expect(near(tree.new_image.inset_bottom, 300.0f) && near(tree.new_image.inset_left, 0.0f),
           "wipe down insets the bottom");

    r.effect = ViewTransitionEffect::Slide;
    tree = sample_view_transition_tree(r, 0.5f);
    expect(near(tree.old_image.translate_x, -150.0f) && near(tree.new_image.translate_x, 150.0f),
           "slide moves both images");
    tree = sample_view_transition_tree(r, 1.0f);
    expect(near(tree.new_image.translate_x, 0.0f), "slide ends with the new image in place");
    expect(tree.old_image.z_index < tree.new_image.z_index, "new image above old");
}

void origin_rules() {
    ViewTransitionController vt;
    auto env = window();
    env.has_pointer = true;
    env.pointer_x = 10.0f;
    env.pointer_y = 20.0f;
    vt.set_environment(env);
    auto spec = linear_spec(ViewTransitionEffect::CircleReveal);
    spec.origin.kind = ViewTransitionOriginKind::Pointer;
    vt.start({}, spec);
    vt.tick(0.0);
    expect(near(vt.pseudo_tree().vars.x, 10.0f) && near(vt.pseudo_tree().vars.y, 20.0f),
           "pointer origin");
    vt.skip();
    vt.tick(0.1);

    env.has_pointer = false;
    vt.set_environment(env);
    vt.start({}, spec);
    vt.tick(0.2);
    expect(near(vt.pseudo_tree().vars.x, 400.0f) && near(vt.pseudo_tree().vars.y, 300.0f),
           "pointer origin falls back to the center");
    vt.skip();
    vt.tick(0.3);

    spec.origin = {ViewTransitionOriginKind::Point, 5.0f, 6.0f};
    vt.start({}, spec);
    vt.tick(0.4);
    expect(near(vt.pseudo_tree().vars.x, 5.0f) && near(vt.pseudo_tree().vars.w, 800.0f),
           "explicit origin and --vt-w");
}

void skip_reasons() {
    struct Case {
        const char* name;
        ViewTransitionSkipReason expected;
        void (*configure)(ViewTransitionEnvironment&);
    };
    const Case cases[] = {
        {"reduced motion", ViewTransitionSkipReason::ReducedMotion,
         [](ViewTransitionEnvironment& e) { e.reduced_motion = true; }},
        {"battery saver", ViewTransitionSkipReason::LowPower,
         [](ViewTransitionEnvironment& e) { e.battery_saver = true; }},
        {"hidden", ViewTransitionSkipReason::Hidden,
         [](ViewTransitionEnvironment& e) { e.visible = false; }},
        {"budget", ViewTransitionSkipReason::Budget,
         [](ViewTransitionEnvironment& e) { e.max_texture_bytes = 1000; }},
    };
    for (const auto& c : cases) {
        FakeTextures textures;
        ViewTransitionController vt(&textures);
        auto env = window();
        c.configure(env);
        vt.set_environment(env);
        int applied = 0;
        auto handle = vt.start([&] { ++applied; }, linear_spec(ViewTransitionEffect::CircleReveal));
        vt.tick(0.0);
        expect(applied == 1, c.name);
        expect(handle.ready.resolved() && handle.finished.resolved(), c.name);
        expect(handle.finished.reason() == c.expected, c.name);
        expect(vt.state() == ViewTransitionState::Idle && textures.live == 0 &&
                   textures.acquired == 0,
               c.name);
        expect(vt.last_outcome() == ViewTransitionOutcome::Skipped, c.name);
    }
    expect(view_transition_skip_reason_name(ViewTransitionSkipReason::UserSkip) == "userSkip",
           "reason name");

    // The default 64 MiB budget: 4K fits, 5K does not (spec section 9).
    ViewTransitionEnvironment k4;
    k4.width = 3840.0f;
    k4.height = 2160.0f;
    expect(view_transition_texture_bytes(k4) == 66355200ull &&
               view_transition_texture_bytes(k4) <= k4.max_texture_bytes,
           "4K fits");
    k4.width = 5120.0f;
    k4.height = 2880.0f;
    expect(view_transition_texture_bytes(k4) == 117964800ull &&
               view_transition_texture_bytes(k4) > k4.max_texture_bytes,
           "5K exceeds");
    // DPI scale counts pixels, not dips.
    ViewTransitionEnvironment dpi = window();
    dpi.dpi_scale = 2.0f;
    expect(view_transition_texture_bytes(dpi) == 800ull * 2 * 600 * 2 * 4 * 2,
           "dpi scales the texture bytes");
}

void texture_allocation_failure_skips() {
    FakeTextures textures;
    textures.allow = false;
    ViewTransitionController vt(&textures);
    vt.set_environment(window());
    int applied = 0;
    auto handle = vt.start([&] { ++applied; }, linear_spec(ViewTransitionEffect::Crossfade));
    vt.tick(0.0);
    expect(applied == 1 && handle.finished.reason() == ViewTransitionSkipReason::Budget,
           "allocation failure is a budget skip");
}

void reduced_motion_crossfade() {
    ViewTransitionController vt;
    auto env = window();
    env.reduced_motion = true;
    vt.set_environment(env);
    auto spec = linear_spec(ViewTransitionEffect::CircleReveal, 320.0f);
    spec.reduced_motion = ViewTransitionReducedMotion::Crossfade;
    vt.start({}, spec);
    vt.tick(0.0);
    expect(vt.pseudo_tree().new_image.clip == ViewTransitionClipKind::None,
           "circle-reveal never runs under reduced motion");
    expect(near(vt.pseudo_tree().vars.duration_ms, 120.0f), "crossfade capped at 120 ms");
    vt.tick(0.12);
    expect(near(vt.pseudo_tree().vars.progress, 1.0f),
           "capped crossfade reaches the end at 120 ms");
}

void user_skip() {
    FakeTextures textures;
    ViewTransitionController vt(&textures);
    vt.set_environment(window());
    auto handle = vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
    vt.tick(0.0);
    handle.skip();
    handle.skip();
    expect(!handle.finished.resolved(),
           "skip resolves at the next tick boundary, not inside skip()");
    expect(textures.live == 0, "textures released at once");
    vt.tick(0.016);
    expect(handle.finished.resolved() &&
               handle.finished.reason() == ViewTransitionSkipReason::UserSkip,
           "user skip reason");
    expect(vt.full_damage(), "skip out of a composition redraws the window");
    expect(!vt.needs_tick(), "idle after skip");
    vt.tick(0.032);
    expect(!vt.full_damage(), "damage is one-shot");

    // Skipping a queued transition still runs its update.
    int applied = 0;
    auto queued = vt.start([&] { ++applied; }, linear_spec(ViewTransitionEffect::Crossfade));
    queued.skip();
    vt.tick(0.05);
    expect(applied == 1 && queued.finished.reason() == ViewTransitionSkipReason::UserSkip,
           "queued skip applies the state");
    queued.skip();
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

void resize_and_hidden_skip() {
    FakeTextures textures;
    ViewTransitionController vt(&textures);
    vt.set_environment(window());
    auto a = vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
    vt.tick(0.0);
    auto env = window();
    env.width = 1024.0f;
    vt.set_environment(env);
    expect(textures.live == 0, "resize releases stale-size textures");
    vt.tick(0.016);
    expect(a.finished.reason() == ViewTransitionSkipReason::Resize, "resize skips");

    auto b = vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
    vt.tick(0.1);
    env.visible = false;
    vt.set_environment(env);
    vt.tick(0.116);
    expect(b.finished.reason() == ViewTransitionSkipReason::Hidden && textures.live == 0,
           "hidden skips, never pauses");
}

void error_in_update_skips_and_rethrows() {
    FakeTextures textures;
    ViewTransitionController vt(&textures);
    vt.set_environment(window());
    int later = 0;
    auto handle = vt.start([] { throw std::runtime_error("boom"); },
                           linear_spec(ViewTransitionEffect::Crossfade));
    vt.start([&] { ++later; }, linear_spec(ViewTransitionEffect::Crossfade));
    bool caught = false;
    try {
        vt.tick(0.0);
    } catch (const std::runtime_error&) {
        caught = true;
    }
    expect(caught, "update exception reaches the caller");
    expect(later == 1, "other updates in the batch still apply");
    expect(handle.finished.resolved() &&
               handle.finished.reason() == ViewTransitionSkipReason::Error,
           "error skip reason");
    expect(textures.live == 0 && vt.state() == ViewTransitionState::Idle,
           "state is clean after the error");
}

void completion_callbacks_at_boundary_and_shutdown() {
    ViewTransitionController vt;
    vt.set_environment(window());
    int finished_calls = 0;
    int ready_calls = 0;
    auto handle = vt.start({}, linear_spec(ViewTransitionEffect::Crossfade, 100.0f));
    handle.ready.then([&] { ++ready_calls; });
    handle.finished.then([&] { ++finished_calls; });
    vt.tick(0.0);
    expect(ready_calls == 1 && finished_calls == 0, "ready callback at the first tick");
    vt.tick(0.1);
    vt.tick(0.2);
    expect(finished_calls == 1, "finished callback once");
    int late = 0;
    handle.finished.then([&] { ++late; });
    expect(late == 1, "then on a resolved completion runs at once");

    ViewTransitionController other;
    other.set_environment(window());
    int after_shutdown = 0;
    auto h = other.start({}, linear_spec(ViewTransitionEffect::Crossfade));
    h.finished.then([&] { ++after_shutdown; });
    other.tick(0.0);
    other.shutdown();
    other.tick(1.0);
    h.skip();
    expect(after_shutdown == 0 && !h.finished.resolved(), "no callback runs after shutdown");
    other.start({}, linear_spec(ViewTransitionEffect::Crossfade));
    other.tick(2.0);
    expect(other.state() == ViewTransitionState::Idle, "start after shutdown is inert");
}

void zero_duration_and_seed() {
    ViewTransitionController vt;
    vt.set_environment(window());
    auto h = vt.start({}, linear_spec(ViewTransitionEffect::Crossfade, 0.0f));
    vt.tick(0.0);
    expect(near(vt.pseudo_tree().vars.progress, 1.0f),
           "zero duration composes the final frame at once");
    vt.tick(0.016);
    expect(h.finished.resolved(), "zero duration finishes on the next tick");
    const auto seed1 = vt.seed();
    vt.start({}, linear_spec(ViewTransitionEffect::Crossfade, 0.0f));
    vt.tick(0.1);
    expect(vt.seed() != seed1, "seed changes with the transition counter");

    ViewTransitionController twin;
    twin.set_environment(window());
    twin.start({}, linear_spec(ViewTransitionEffect::Crossfade, 0.0f));
    twin.tick(0.0);
    expect(twin.seed() == seed1, "same counter and effect give the same seed");
    expect(view_transition_token_ms(ViewTransitionDurationToken::Fast) == 120.0f &&
               view_transition_token_ms(ViewTransitionDurationToken::Normal) == 200.0f &&
               view_transition_token_ms(ViewTransitionDurationToken::Slow) == 320.0f,
           "duration tokens");
}

} // namespace

int main() {
    lifecycle_and_progress();
    easing_default_is_ease_in_out();
    built_in_effects();
    origin_rules();
    skip_reasons();
    texture_allocation_failure_skips();
    reduced_motion_crossfade();
    user_skip();
    interruption();
    same_tick_starts_coalesce();
    capture_busy_holds_a_queued_start();
    resize_and_hidden_skip();
    error_in_update_skips_and_rethrows();
    completion_callbacks_at_boundary_and_shutdown();
    zero_duration_and_seed();
    return failures == 0 ? 0 : 1;
}

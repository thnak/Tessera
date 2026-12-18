// SPDX-License-Identifier: MIT

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/view_transition.hpp"

#include <cstdint>

namespace {

using namespace tessera::ui::animation;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "view_transition_environment: " << message << "\n";
        ++failures;
    }
}

struct FakeTextures final : ViewTransitionTextures {
    int live = 0;
    bool acquire(std::uint32_t, std::uint32_t) override {
        ++live;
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

void environment_changes_skip_and_diagnostics() {
    FakeTextures textures;
    ViewTransitionController vt(&textures);
    vt.set_environment(window());
    auto a = vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
    vt.tick(0.0);
    auto fold = window();
    fold.fold_posture = 1;
    vt.set_environment(fold);
    expect(textures.live == 0, "fold posture change releases the pair");
    vt.tick(0.016);
    expect(a.finished.reason() == ViewTransitionSkipReason::Resize, "fold posture skips as resize");

    auto b = vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
    vt.tick(0.1);
    auto scaled = fold;
    scaled.dpi_scale = 2.0f;
    vt.set_environment(scaled);
    vt.tick(0.116);
    expect(b.finished.reason() == ViewTransitionSkipReason::Resize, "DPI change skips as resize");

    auto c = vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
    vt.tick(0.2);
    auto occluded = scaled;
    occluded.occluded = true;
    vt.set_environment(occluded);
    vt.tick(0.216);
    expect(c.finished.reason() == ViewTransitionSkipReason::Hidden && textures.live == 0,
           "occlusion skips as hidden, never pauses");

    struct Seen {
        int calls = 0;
        ViewTransitionSkipReason reason = ViewTransitionSkipReason::None;
        std::uint64_t requested = 0;
        std::uint64_t limit = 0;
    } seen;
    ViewTransitionDiagnostics diagnostics;
    diagnostics.context = &seen;
    diagnostics.on_skip = [](void* context, ViewTransitionSkipReason reason,
                             std::uint64_t requested, std::uint64_t limit) {
        auto* out = static_cast<Seen*>(context);
        ++out->calls;
        out->reason = reason;
        out->requested = requested;
        out->limit = limit;
    };
    ViewTransitionController budget_vt;
    budget_vt.set_diagnostics(diagnostics);
    auto small = window();
    small.max_texture_bytes = 1000;
    budget_vt.set_environment(small);
    auto budget_handle = budget_vt.start({}, linear_spec(ViewTransitionEffect::Crossfade));
    budget_vt.tick(0.0);
    expect(budget_handle.finished.reason() == ViewTransitionSkipReason::Budget,
           "budget policy skip");
    expect(seen.calls == 1 && seen.reason == ViewTransitionSkipReason::Budget &&
               seen.requested == view_transition_texture_bytes(small) && seen.limit == 1000,
           "the budget skip reports its diagnostic with requested and limit bytes");

    // A normal transition finish is not a skip and reports no skip diagnostic.
    seen.calls = 0;
    FakeTextures ok_textures;
    ViewTransitionController done_vt(&ok_textures);
    done_vt.set_diagnostics(diagnostics);
    done_vt.set_environment(window());
    auto done_handle = done_vt.start({}, linear_spec(ViewTransitionEffect::Crossfade, 100.0f));
    done_vt.tick(0.0);
    done_vt.tick(0.11);
    const std::uint32_t frames = done_vt.composed_frames();
    done_vt.tick(0.2);
    expect(done_handle.finished.resolved() &&
               done_handle.finished.reason() == ViewTransitionSkipReason::None,
           "normal finish resolves without a skip reason");
    expect(seen.calls == 0, "a normal finish emits no skip diagnostic");
    // Quiescence: after Finished a static scene asks for no ticks, no damage and no composed
    // frames, so the host presents nothing (spec section 12 resources).
    bool quiet = true;
    for (int i = 0; i < 8; ++i) {
        done_vt.tick(0.25 + static_cast<double>(i) * 0.016);
        quiet = quiet && !done_vt.needs_tick() && !done_vt.full_damage() &&
                done_vt.state() == ViewTransitionState::Idle &&
                done_vt.composed_frames() == frames && ok_textures.live == 0;
    }
    expect(quiet, "zero ticks, damage, composed frames or held textures after Finished");
    expect(done_vt.last_outcome() == ViewTransitionOutcome::Finished, "finished outcome stays");
}

} // namespace

int main() {
    environment_changes_skip_and_diagnostics();
    if (failures != 0) {
        tessera::testing::err() << "view_transition_environment: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "view_transition_environment: ok\n";
    return 0;
}

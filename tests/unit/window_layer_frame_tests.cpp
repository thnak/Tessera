// SPDX-License-Identifier: MIT

// The layer-only frame shape (ADR-146 section 4, landing 5 follow-up, issue #1854): the one
// decision both window drivers use. With a fake compositor and a manual clock, it proves that
// nothing dirty presents nothing, a dirty layer alone presents one layer and zero UI frames, a
// dirty UI keeps today's behaviour, both present UI then layers in z-order, a hidden layer presents
// nothing, a layer-only frame waits for the frame pacer, and a device loss recreates each layer
// lazily on its next present. No OS, no GPU, no wall clock.

#include "layer_frame_policy.hpp"
#include "tessera/app/idle_policy.hpp"
#include "tessera/hal/manual_platform.hpp"
#include "tessera/rendering/frame_graph/frame_graph_diagnostics.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/frame_pacer.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace {

namespace app = tessera::app;
namespace detail = tessera::app::detail;
namespace fg = tessera::rendering::frame_graph;
namespace hal = tessera::hal;
namespace runtime = tessera::runtime;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "window_layer_frame: " << message << "\n";
        ++failures;
    }
    return condition;
}

hal::CompositorLayerDesc layer_desc(std::uint32_t width = 32, std::uint32_t height = 16,
                                    std::int32_t z_order = hal::kLayerZUiTarget) {
    hal::CompositorLayerDesc desc;
    desc.extent = hal::LayerExtent{width, height};
    desc.z_order = z_order;
    return desc;
}

class StubWindow final : public hal::Window {
public:
    [[nodiscard]] hal::WindowMetrics metrics() const override {
        return hal::WindowMetrics{};
    }
    std::size_t poll_events(std::span<hal::WindowEvent>) override {
        return 0;
    }
    void show() override {}
    void hide() override {}
    void request_redraw() override {}
    void close() override {}
};

struct Fixture {
    Fixture()
        : platform(hal::PlatformDesc{}),
          compositor(platform.manual_compositor()) {}

    app::WindowFrameStats& stats() noexcept {
        return frame_stats;
    }

    hal::ManualPlatform platform;
    hal::ManualCompositor& compositor;
    StubWindow window;
    detail::WindowLayerRegistry registry;
    fg::FrameGraphDiagnostics diagnostics;
    app::WindowFrameStats frame_stats;
    // Synthetic UI frames this fixture presented. A layer-only frame never increments it.
    std::uint32_t ui_frames = 0;
};

hal::LayerId add_layer(Fixture& fixture, const hal::CompositorLayerDesc& desc) {
    auto layer = fixture.compositor.create_layer(fixture.window, desc);
    if (!layer) {
        return hal::kInvalidLayerId;
    }
    return fixture.registry.add(std::move(*layer));
}

// Mirrors one driver iteration using the shared decision and present helper. Returns whether the
// iteration presented anything.
bool step(Fixture& fixture, bool ui_wanted) {
    const detail::LayerFramePlan plan =
        detail::plan_layer_frame(ui_wanted, fixture.registry.wants_frame());
    if (plan.shape == detail::LayerFrameShape::Idle) {
        return false;
    }
    if (plan.render_ui) {
        // The UI target acquired, painted and presented; only the layer pass follows.
        ++fixture.ui_frames;
    }
    if (!plan.present_layers) {
        return plan.render_ui;
    }
    const std::size_t presented =
        detail::present_layers_for_frame(fixture.registry, fixture.diagnostics, fixture.stats(),
                                         plan.render_ui ? detail::LayerFrameShape::UiThenLayers
                                                        : detail::LayerFrameShape::LayerOnly);
    return presented > 0 || plan.render_ui;
}

std::vector<hal::LayerId> presents(const hal::ManualCompositor& compositor) {
    std::vector<hal::LayerId> ids;
    for (const hal::LayerCall& call : compositor.calls()) {
        if (call.kind == hal::LayerCallKind::Present) {
            ids.push_back(call.layer);
        }
    }
    return ids;
}

void nothing_dirty_presents_nothing() {
    Fixture fixture;
    expect(detail::plan_layer_frame(false, fixture.registry.wants_frame()).shape ==
               detail::LayerFrameShape::Idle,
           "an empty stack and no UI work is idle");
    expect(!step(fixture, false), "an idle iteration presents nothing");
    expect(fixture.compositor.present_count() == 0, "no layer present on an idle iteration");

    const hal::LayerId id = add_layer(fixture, layer_desc());
    expect(id.valid(), "the layer is created");
    expect(detail::plan_layer_frame(false, fixture.registry.wants_frame()).shape ==
               detail::LayerFrameShape::LayerOnly,
           "a new layer alone asks for a layer-only frame");
    expect(step(fixture, false), "the layer-only frame presents");
    expect(fixture.compositor.present_count() == 1, "exactly one layer presented");
    expect(fixture.stats().layer_only_frames == 1, "the frame is counted as layer-only");
    expect(fixture.stats().frames == 0 && fixture.stats().presented == 0,
           "a layer-only frame paints and presents no UI target");
    expect(fixture.ui_frames == 0, "no UI frame ran");

    expect(detail::plan_layer_frame(false, fixture.registry.wants_frame()).shape ==
               detail::LayerFrameShape::Idle,
           "a settled stack and no UI work is idle again");
    expect(!step(fixture, false), "a settled stack presents nothing");
    expect(fixture.compositor.present_count() == 1, "the settled stack presented nothing more");
}

void layer_only_frame_records_the_planner_configuration() {
    Fixture fixture;
    (void)add_layer(fixture, layer_desc());
    expect(step(fixture, false), "the dirty layer presents");
    expect(fixture.stats().frame_graph_configuration == fg::kFrameConfigurationLayerOnly,
           "the layer-only shape uses the planner's configuration sample");
    expect(fixture.stats().frame_graph_passes == 0, "a layer-only frame has no graph passes");
    expect(fixture.stats().frame_graph_cache_hits == 0 &&
               fixture.stats().frame_graph_cache_misses == 0,
           "a layer-only frame does not move the plan cache");
    expect(fixture.stats().underlay_hook == false && fixture.stats().overlay_hook == false,
           "no underlay/overlay hook is reported");
}

void ui_only_keeps_todays_behaviour() {
    Fixture fixture;
    const detail::LayerFramePlan plan = detail::plan_layer_frame(true, false);
    expect(plan.shape == detail::LayerFrameShape::UiOnly, "a dirty UI alone is the UI-only shape");
    expect(plan.render_ui && !plan.present_layers, "the UI renders and no layer presents");
    expect(step(fixture, true), "the UI frame presents");
    expect(fixture.ui_frames == 1, "one UI frame ran");
    expect(fixture.stats().layer_only_frames == 0, "the UI frame is not a layer-only frame");
    expect(fixture.compositor.present_count() == 0, "no layer was dirty, so none presented");
}

void both_dirty_present_ui_then_layers_in_order() {
    Fixture fixture;
    const hal::LayerId above = add_layer(fixture, layer_desc(8, 8, 2));
    const hal::LayerId below = add_layer(fixture, layer_desc(8, 8, -1));
    expect(above.valid() && below.valid(), "two layers are created");

    const detail::LayerFramePlan plan = detail::plan_layer_frame(true, true);
    expect(plan.shape == detail::LayerFrameShape::UiThenLayers, "both dirty is UI then layers");
    expect(step(fixture, true), "the UI and both layers present");
    expect(fixture.ui_frames == 1, "the UI target presented once");
    expect(presents(fixture.compositor) == std::vector<hal::LayerId>{below, above},
           "the layers follow the UI target in (z_order, creation) order");
    expect(fixture.stats().layer_presents == 2, "both layer presents are counted");
    expect(fixture.stats().layer_only_frames == 0,
           "the UI target presented, so the frame is not layer-only");
}

void hidden_layer_dirty_presents_nothing() {
    Fixture fixture;
    const hal::LayerId id = add_layer(fixture, layer_desc());
    expect(id.valid(), "the layer is created");
    (void)step(fixture, false); // first content reaches the screen
    hal::CompositorLayer* live = fixture.registry.find(id);
    expect(live != nullptr, "the live layer is reachable");
    if (live == nullptr) {
        return;
    }
    live->set_visible(false);
    expect(!fixture.registry.mark_dirty(id), "a hidden layer cannot be marked dirty");
    expect(detail::plan_layer_frame(false, fixture.registry.wants_frame()).shape ==
               detail::LayerFrameShape::Idle,
           "a hidden layer asks for no frame");
    expect(!step(fixture, false), "nothing presents");
    expect(fixture.compositor.present_count() == 1, "the hidden layer presented nothing");
}

void device_loss_recreates_lazily() {
    Fixture fixture;
    expect(add_layer(fixture, layer_desc(8, 8, 1)).valid(), "the first layer is created");
    expect(add_layer(fixture, layer_desc(8, 8, 3)).valid(), "the second layer is created");
    (void)step(fixture, false); // first content
    expect(fixture.compositor.recreate_count() == 0, "healthy layers never recreate");

    fixture.registry.device_lost();
    expect(fixture.registry.wants_frame(), "the loss asks for the frame that recreates the layers");
    expect(detail::plan_layer_frame(false, fixture.registry.wants_frame()).shape ==
               detail::LayerFrameShape::LayerOnly,
           "the recovery frame is layer-only");
    expect(step(fixture, false), "the recovery frame presents");
    expect(fixture.compositor.recreate_count() == 2, "each layer recreated exactly once");
    expect(!step(fixture, false), "the recovered stack settles");
    expect(fixture.compositor.recreate_count() == 2, "a later frame does not recreate again");
}

void layer_only_frame_waits_for_the_pacer() {
    Fixture fixture;
    runtime::ManualClock clock;
    runtime::FramePacer pacer(runtime::FramePacerConfig{60.0});
    pacer.present(clock.now_seconds());
    (void)add_layer(fixture, layer_desc());
    expect(detail::plan_layer_frame(false, fixture.registry.wants_frame()).shape ==
               detail::LayerFrameShape::LayerOnly,
           "the dirty layer asks for a layer-only frame");

    const auto present_if_due = [&] {
        if (!pacer.ready(clock.now_seconds()).render_now) {
            return false;
        }
        const bool presented = step(fixture, false);
        pacer.present(clock.now_seconds());
        return presented;
    };
    expect(!present_if_due(), "the pacer gates the layer-only frame");
    expect(fixture.compositor.present_count() == 0, "nothing presents before the deadline");
    clock.advance(pacer.interval_seconds());
    expect(present_if_due(), "the layer-only frame presents at the pacer deadline");
    expect(fixture.compositor.present_count() == 1, "exactly one layer presented");
    expect(!present_if_due(), "the settled stack presents nothing more");
}

} // namespace

int main() {
    nothing_dirty_presents_nothing();
    layer_only_frame_records_the_planner_configuration();
    ui_only_keeps_todays_behaviour();
    both_dirty_present_ui_then_layers_in_order();
    hidden_layer_dirty_presents_nothing();
    device_loss_recreates_lazily();
    layer_only_frame_waits_for_the_pacer();
    if (failures != 0) {
        tessera::testing::err() << "window_layer_frame: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "window_layer_frame tests passed\n";
    return 0;
}

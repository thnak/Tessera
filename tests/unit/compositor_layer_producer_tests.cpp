// SPDX-License-Identifier: MIT

// The app-facing OS-layer producer (ADR-146 section 7, landing 5 follow-up, issue #1854): an app
// acquires a layer's presentation target, renders into it and presents it, then marks the layer
// dirty so the driver's layer-only frame commits it. Driven by the same `ManualCompositor`, null
// RHI device and layer-frame policy the real window uses, so the whole flow is deterministic:
// exactly one layer present, a static producer presents nothing, two layers present in z-order,
// hide/show commit correctly, a resize and a device loss recreate the target lazily. No OS, no GPU,
// no wall clock.

#include "layer_frame_policy.hpp"
#include "tessera/app/compositor_layer_producer.hpp"
#include "tessera/hal/manual_platform.hpp"
#include "tessera/rendering/frame_graph/frame_graph_diagnostics.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"
#include "window_layer_registry.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

namespace {

namespace app = tessera::app;
namespace detail = tessera::app::detail;
namespace hal = tessera::hal;
namespace rhi = tessera::rendering::rhi;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "compositor_layer_producer: " << message << "\n";
        ++failures;
    }
    return condition;
}

hal::CompositorLayerDesc layer_desc(std::uint32_t width = 64, std::uint32_t height = 32,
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
          compositor(platform.manual_compositor()),
          device(tessera::rendering::null::create_null_device(rhi::DeviceDesc{})) {}

    // Mirrors one driver iteration: choose the frame shape from the registry's dirty state and
    // present the dirty layers exactly as the window driver does.
    bool step() {
        const detail::LayerFramePlan plan = detail::plan_layer_frame(false, registry.wants_frame());
        if (plan.shape == detail::LayerFrameShape::Idle) {
            return false;
        }
        return detail::present_layers_for_frame(registry, diagnostics, stats,
                                                detail::LayerFrameShape::LayerOnly) > 0;
    }

    hal::ManualPlatform platform;
    hal::ManualCompositor& compositor;
    std::unique_ptr<rhi::Device> device;
    StubWindow window;
    detail::WindowLayerRegistry registry;
    tessera::rendering::frame_graph::FrameGraphDiagnostics diagnostics;
    app::WindowFrameStats stats;
};

// Creates a layer on the fake compositor and registers it with the window registry.
hal::LayerId add_layer(Fixture& fixture, const hal::CompositorLayerDesc& desc) {
    auto layer = fixture.compositor.create_layer(fixture.window, desc);
    if (!layer) {
        return hal::kInvalidLayerId;
    }
    return fixture.registry.add(std::move(*layer));
}

// Records one trivial frame. The null backend presents no real image (image_target() is null), so
// this only proves a producer drive never records a pass it cannot; the real render into an
// acquired target is exercised by the Wayland GPU test.
bool record_frame(Fixture& fixture) {
    auto commands = fixture.device->create_command_list();
    if (commands == nullptr) {
        return false;
    }
    commands->submit();
    return true;
}

void one_frame_presents_exactly_once() {
    Fixture fixture;
    const hal::LayerId id = add_layer(fixture, layer_desc());
    expect(id.valid(), "the layer is created");
    if (!id.valid()) {
        return;
    }
    hal::CompositorLayer* layer = fixture.registry.find(id);
    expect(layer != nullptr, "the layer is reachable through the registry");
    if (layer == nullptr) {
        return;
    }
    app::CompositorLayerProducer producer(*fixture.device, *layer);
    // The target is lazy: creating the producer touches neither the device nor the layer.
    expect(producer.target_creations() == 0 && !producer.target_ready(),
           "a fresh producer has no presentation target until it is asked");

    // A new layer starts dirty: its first content reaches the screen once. That is not the
    // producer's doing, so drain it before driving the producer.
    expect(fixture.step(), "the new layer presents its first content");
    const std::uint32_t presents_before = fixture.compositor.present_count();
    const std::uint32_t layer_only_before = fixture.stats.layer_only_frames;

    const auto image = producer.acquire();
    expect(image.has_value(), "the producer acquires an image");
    if (!image) {
        return;
    }
    expect(producer.target_creations() == 1, "the first acquire creates the target once");
    // The null backend has no swapchain image target; the producer returns null rather than a
    // dangling pointer. A real backend returns the acquired image's target.
    expect(producer.image_target(*image) == nullptr,
           "the null backend exposes no image target to render into");
    expect(record_frame(fixture), "the app records a frame");
    expect(producer.present(*image).has_value(), "the producer presents the image");
    expect(producer.acquire_count() == 1 && producer.present_count() == 1,
           "one acquire and one present are counted");

    // The driver presents the layer only because the app marked it dirty.
    expect(!fixture.registry.wants_frame(), "before marking, the layer is not dirty");
    expect(fixture.registry.mark_dirty(id), "the app marks the changed layer");
    expect(fixture.step(), "the layer-only frame presents the layer");
    expect(fixture.compositor.present_count() == presents_before + 1,
           "the layer presented exactly once");
    expect(fixture.compositor.find(id)->present_count == presents_before + 1,
           "the per-layer present count matches");
    expect(fixture.stats.layer_only_frames == layer_only_before + 1, "the frame is layer-only");
    expect(fixture.stats.frames == 0 && fixture.stats.presented == 0,
           "the UI target was never acquired or presented");
    expect(!fixture.step(), "a settled producer presents nothing more");
    expect(fixture.compositor.present_count() == presents_before + 1, "no second present happened");
}

void static_producer_presents_no_frames() {
    Fixture fixture;
    const hal::LayerId id = add_layer(fixture, layer_desc());
    expect(id.valid(), "the layer is created");
    if (!id.valid()) {
        return;
    }
    hal::CompositorLayer* layer = fixture.registry.find(id);
    if (layer == nullptr) {
        return;
    }
    app::CompositorLayerProducer producer(*fixture.device, *layer);
    // First content reaches the screen once (a new layer starts dirty); after that it is static.
    expect(fixture.step(), "the new layer presents once");
    expect(fixture.compositor.present_count() == 1, "one layer present");
    expect(!fixture.step(), "a static layer presents nothing");
    expect(fixture.compositor.present_count() == 1, "still one layer present");
    expect(producer.acquire_count() == 0 && producer.present_count() == 0,
           "a producer that never acquired or presented counts nothing");
    expect(producer.target_creations() == 0, "a producer that never rendered never made a target");
}

void two_layers_present_in_z_order() {
    Fixture fixture;
    const hal::LayerId above = add_layer(fixture, layer_desc(8, 8, 2));
    const hal::LayerId below = add_layer(fixture, layer_desc(8, 8, -1));
    expect(above.valid() && below.valid(), "two layers are created");
    if (!above.valid() || !below.valid()) {
        return;
    }
    hal::CompositorLayer* above_layer = fixture.registry.find(above);
    hal::CompositorLayer* below_layer = fixture.registry.find(below);
    if (above_layer == nullptr || below_layer == nullptr) {
        return;
    }
    app::CompositorLayerProducer above_producer(*fixture.device, *above_layer);
    app::CompositorLayerProducer below_producer(*fixture.device, *below_layer);
    for (app::CompositorLayerProducer* producer : {&above_producer, &below_producer}) {
        const auto image = producer->acquire();
        expect(image.has_value(), "each producer acquires an image");
        if (!image) {
            return;
        }
        expect(producer->present(*image).has_value(), "each producer presents its image");
    }
    expect(fixture.step(), "both dirty layers present in one frame");
    const auto calls = fixture.compositor.calls();
    std::vector<hal::LayerId> presents;
    for (const hal::LayerCall& call : calls) {
        if (call.kind == hal::LayerCallKind::Present) {
            presents.push_back(call.layer);
        }
    }
    expect(presents == std::vector<hal::LayerId>{below, above},
           "the layers present in (z_order, creation) order");
    expect(above_producer.present_count() == 1 && below_producer.present_count() == 1,
           "each producer presented its own frame once");
}

void hide_and_show_commit_correctly() {
    Fixture fixture;
    const hal::LayerId id = add_layer(fixture, layer_desc());
    if (!expect(id.valid(), "the layer is created")) {
        return;
    }
    hal::CompositorLayer* layer = fixture.registry.find(id);
    if (layer == nullptr) {
        return;
    }
    app::CompositorLayerProducer producer(*fixture.device, *layer);
    const auto image = producer.acquire();
    expect(image.has_value(), "the producer acquires an image");
    if (image) {
        expect(producer.present(*image).has_value(), "the producer presents its image");
    }
    expect(fixture.registry.mark_dirty(id) && fixture.step(), "the first frame presents");
    expect(fixture.compositor.present_count() == 1, "one present so far");

    layer->set_visible(false);
    expect(!fixture.registry.mark_dirty(id), "a hidden layer cannot be marked");
    expect(!fixture.registry.wants_frame(), "a hidden layer requests no frame");
    expect(!fixture.step(), "a hidden layer commits nothing");
    expect(fixture.compositor.present_count() == 1, "the hidden layer did not present");

    layer->set_visible(true);
    expect(fixture.registry.mark_dirty(id), "showing the layer lets it be marked again");
    expect(fixture.step(), "the shown layer presents");
    expect(fixture.compositor.present_count() == 2, "the shown layer presented once more");
}

void resize_recreates_the_target_lazily() {
    Fixture fixture;
    const hal::LayerId id = add_layer(fixture, layer_desc(64, 32));
    if (!expect(id.valid(), "the layer is created")) {
        return;
    }
    hal::CompositorLayer* layer = fixture.registry.find(id);
    if (layer == nullptr) {
        return;
    }
    app::CompositorLayerProducer producer(*fixture.device, *layer);
    auto image = producer.acquire();
    expect(image.has_value(), "the initial target acquires");
    if (!image) {
        return;
    }
    expect(producer.present(*image).has_value(), "the initial image presents");
    expect(layer->set_extent(hal::LayerExtent{128, 64}), "the layer resizes");
    // The resize is adopted by the next acquire (the swapchain reports OutOfDate once and the
    // producer retries), so the app sees a usable image without handling OutOfDate itself.
    image = producer.acquire();
    expect(image.has_value(), "the resized target acquires on the next frame");
    if (image) {
        expect(producer.present(*image).has_value(), "the resized image presents");
    }
    expect(producer.acquire_count() == 2 && producer.present_count() == 2,
           "each successful frame is counted once");
    expect(producer.target_creations() == 1,
           "a resize reuses the swapchain instead of creating a second target");
}

void device_loss_recreates_lazily() {
    Fixture fixture;
    const hal::LayerId id = add_layer(fixture, layer_desc());
    if (!expect(id.valid(), "the layer is created")) {
        return;
    }
    hal::CompositorLayer* layer = fixture.registry.find(id);
    if (layer == nullptr) {
        return;
    }
    app::CompositorLayerProducer producer(*fixture.device, *layer);
    auto image = producer.acquire();
    expect(image.has_value(), "the healthy target acquires");
    if (image) {
        expect(producer.present(*image).has_value(), "the healthy image presents");
    }
    expect(producer.target_creations() == 1, "one target was created");

    // The device is lost: the layer drops its handle and asks for a lazy recreation, and the
    // producer drops its swapchain. While the handle is empty no target can be created.
    layer->device_lost();
    producer.device_lost();
    expect(producer.device_losses() == 1, "the producer records the device loss");
    expect(layer->present_handle().window == nullptr, "the layer has no handle after the loss");
    expect(!producer.acquire().has_value(), "no target can be created without a handle");
    expect(producer.target_creations() == 1, "the failed acquire created no target");

    // The layer's next commit recreates its target; the producer then recreates its swapchain on
    // the next acquire, without a device-wide wait.
    layer->present();
    expect(layer->present_handle().window != nullptr, "the layer recreated its handle");
    image = producer.acquire();
    expect(image.has_value(), "the producer recreates its target on the next acquire");
    if (image) {
        expect(producer.present(*image).has_value(), "the recreated image presents");
    }
    expect(producer.target_creations() == 2, "the target was recreated exactly once");
    expect(producer.acquire_count() == 2 && producer.present_count() == 2,
           "the recovered frames are counted");
}

} // namespace

int main() {
    one_frame_presents_exactly_once();
    static_producer_presents_no_frames();
    two_layers_present_in_z_order();
    hide_and_show_commit_correctly();
    resize_recreates_the_target_lazily();
    device_loss_recreates_lazily();
    if (failures != 0) {
        tessera::testing::err() << "compositor_layer_producer: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "compositor_layer_producer: ok\n";
    return 0;
}

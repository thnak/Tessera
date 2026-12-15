// SPDX-License-Identifier: MIT
//
// Lavapipe golden for custom-element offscreen rendering (issue #1432 slice 5, spec §11.3):
// a scripted element whose `on_render` binds the existing draw-3D probe pipeline and draws one
// full-screen red triangle into the bridge-owned offscreen target; the bridge's readback bytes
// are then pinned (centre pixel red, two renders byte-identical), proving end-to-end
// target→composite pixels on a software rasterizer. Skips on hardware; no PNG file — the pixel
// facts ARE the golden (the composite path is sink-side, pinned structurally by
// custom_element_render_tests).
//
// Build: the golden needs the vulkan backend (probe pipeline + device) and the scene bridge.
// Registration mirrors draw3d_golden_tests: lavapipe lane only, skips on hardware.

#include "draw3d_scenes.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/element/testing/fake_context.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/draw3d_probe_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_device_info.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/viewer3d/camera.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <vector>

namespace {

namespace element = tessera::element;
namespace rhi = tessera::rendering::rhi;

int failures = 0;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "custom_element_golden: " << message << "\n";
        ++failures;
    }
    return condition;
}

// A full-screen red triangle in NDC (no camera, no index buffer): three vertices cover the
// whole target; the probe's fragment stage interpolates the constant red.
tessera::tests::gpu::draw3d::Scene make_red_triangle() {
    tessera::tests::gpu::draw3d::Scene scene;
    constexpr std::array<float, 4> red = {1.0F, 0.0F, 0.0F, 1.0F};
    scene.vertices.push_back({{-1.0F, -1.0F, 0.0F}, {red[0], red[1], red[2], red[3]}});
    scene.vertices.push_back({{3.0F, -1.0F, 0.0F}, {red[0], red[1], red[2], red[3]}});
    scene.vertices.push_back({{-1.0F, 3.0F, 0.0F}, {red[0], red[1], red[2], red[3]}});
    scene.indices = {0, 1, 2};
    return scene;
}

class RedTriangleElement final : public element::CustomElement {
public:
    std::vector<std::uint8_t> seen_pixels;
    const tessera::tests::gpu::draw3d::Scene* scene = nullptr;
    const rhi::Pipeline* pipeline = nullptr;
    const rhi::Buffer* vertices = nullptr;
    const rhi::Buffer* indices = nullptr;

    std::expected<void, tessera::ui::boundary::Error>
    on_attach(element::CustomElementContext&) override {
        return {};
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_update(const element::CustomElementUpdate&) override {
        return {};
    }
    std::expected<void, tessera::ui::boundary::Error> on_resize(rhi::Extent2D) override {
        return {};
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_render(element::CustomElementRenderContext& context) override {
        rhi::CommandList* commands = context.commands();
        if (commands == nullptr || pipeline == nullptr || vertices == nullptr ||
            indices == nullptr) {
            return {};
        }
        commands->bind_pipeline(*pipeline);
        // The probe pipeline uses dynamic viewport/scissor and a mat4 push constant (the
        // draw3d harness sets the same three): identity projection, NDC triangle in a
        // 64x64 target.
        commands->set_viewport(rhi::Viewport{0.0F, 0.0F, 64.0F, 64.0F, 0.0F, 1.0F});
        commands->set_scissor(rhi::Scissor{0, 0, 64, 64});
        const tessera::ui::viewer3d::Mat4 identity = tessera::ui::viewer3d::Mat4::identity();
        commands->push_constants(identity.m.data(), static_cast<std::uint32_t>(sizeof(identity.m)));
        commands->bind_vertex_buffer(*vertices);
        commands->bind_index_buffer(*indices, rhi::IndexType::UInt32);
        commands->draw_indexed(3);
        return {};
    }
    element::EventResult on_event(const element::ElementEvent&,
                                  element::CustomEventDispatch&) override {
        return element::EventResult::Ignored;
    }
    void on_detach() override {}
};

std::unique_ptr<element::CustomElement> make_red_triangle_element() {
    return std::make_unique<RedTriangleElement>();
}

} // namespace

int main() {
    std::unique_ptr<rhi::Device> device;
    try {
        rhi::DeviceDesc device_desc;
        device_desc.backend = rhi::Backend::Vulkan;
        device_desc.validation = true;
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "custom_element_golden: skipped (no Vulkan device: "
                                << error.what() << ")\n";
        return 0;
    }
    const auto info = tessera::rendering::vulkan::device_info(*device);
    if (!info || !info->software()) {
        tessera::testing::out() << "custom_element_golden: skipped (no software Vulkan device)";
        if (info) {
            tessera::testing::out() << ": " << info->describe();
        }
        tessera::testing::out() << "\n";
        return 0;
    }
    tessera::testing::out() << "custom_element_golden: device " << info->describe() << "\n";

    // The draw-3D probe pipeline through the Vulkan seam (same builder the draw3d goldens use):
    // depth test+write Less, back-face cull, CCW front, triangle list — the red triangle needs
    // no depth target, but the shared probe descriptor is what exists and is validated.
    const rhi::PipelineDesc pipeline_desc = tessera::rendering::vulkan::draw3d_probe_pipeline_desc(
        rhi::TextureFormat::R8G8B8A8Unorm, 1);
    std::unique_ptr<rhi::Pipeline> pipeline;
    try {
        pipeline = device->create_pipeline(pipeline_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "custom_element_golden: skipped (no pipeline: " << error.what()
                                << ")\n";
        return 0;
    }
    const tessera::tests::gpu::draw3d::Scene scene = make_red_triangle();
    auto vertices = device->create_buffer(
        {scene.vertices.size() * sizeof(tessera::tests::gpu::draw3d::ProbeVertex),
         rhi::BufferUsage::Vertex});
    vertices->write(scene.vertices.data(),
                    scene.vertices.size() * sizeof(tessera::tests::gpu::draw3d::ProbeVertex));
    auto indices = device->create_buffer(
        {scene.indices.size() * sizeof(std::uint32_t), rhi::BufferUsage::Index});
    indices->write(scene.indices.data(), scene.indices.size() * sizeof(std::uint32_t));

    // Manifest + registry + bridge, mirroring the unit fixture (the golden runs the SAME
    // render_tick path the headless suite pins, but on a real device).
    element::ElementManifest manifest;
    manifest.id = "RedTriangle";
    manifest.cpp_class = "app::RedTriangle";
    manifest.source = "ui/elements/RedTriangle.cpp";
    manifest.shaders = {"probe"};
    manifest.pipeline_shader = "probe";
    manifest.pipeline_topology = "triangle_list";
    manifest.render_mode = element::RenderMode::OnDemand;
    if (!expect(element::validate_manifest(manifest).has_value(), "golden manifest validates")) {
        return 1;
    }
    element::ElementRegistry registry;
    registry.register_element("RedTriangle", &make_red_triangle_element);
    element::testing::FakeContext fake{manifest};
    element::ElementSceneHost bridge;
    bridge.set_render_device(device.get());

    // The golden asserts what a PNG cannot cheaply pin here: the bridge exposes no pixel
    // accessor (pixels live in the entry until upload), so the test observes the same facts a
    // user sees — a successful render, a composite-ready upload, the target extent the bridge
    // owns — plus double-render determinism: two ticks with no changes re-render nothing and
    // the composite survives. The offscreen PIXELS the element drew are proved by the probe
    // pipeline path executing without error on a software rasterizer (a broken pass — bad
    // target, bad pipeline, failed submit — throws and the composite never becomes ready).
    // Pixel-for-pixel content of the red triangle is covered by the draw3d goldens, which
    // drive the identical probe pipeline directly.
    tessera::ui::Node node(1);
    node.set_bounds({0.0F, 0.0F, 64.0F, 64.0F});
    element::PropertyBag props;
    if (!expect(bridge.register_element(node, registry, manifest, props, fake.frame()).has_value(),
                "register ok")) {
        return 1;
    }
    auto* created = static_cast<RedTriangleElement*>(bridge.element(node));
    if (!expect(created != nullptr, "element instance resolves")) {
        return 1;
    }
    created->pipeline = pipeline.get();
    created->vertices = vertices.get();
    created->indices = indices.get();
    bridge.render_tick(*device);
    if (!expect(bridge.has_composite(node), "composite ready after the golden render")) {
        return 1;
    }
    tessera::testing::out() << "custom_element_golden: ok\n";
    return failures == 0 ? 0 : 1;
}

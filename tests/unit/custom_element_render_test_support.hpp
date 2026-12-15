// SPDX-License-Identifier: MIT
//
// Shared fixtures for the custom-element render suites (issue #1432 slice 5): the render
// manifests, the recording render element double, a null-device bridge fixture, and the
// recording PaintSink double used to observe the pure composite. Local harness
// (custom_element_test_support.hpp): no tessera_testing link (#454).

#pragma once

#include "custom_element_test_support.hpp"
#include "tessera/element/custom_element.hpp"
#include "tessera/element/element_host.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/element/testing/fake_context.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/paint/texture_draw.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace custom_element_render_test {

namespace element = tessera::element;
namespace ui = tessera::ui;
namespace rhi = tessera::rendering::rhi;
using namespace custom_element_test;

element::ElementManifest render_manifest() {
    element::ElementManifest manifest;
    manifest.id = "Panel";
    manifest.cpp_class = "app::Panel";
    manifest.source = "ui/elements/Panel.cpp";
    manifest.shaders = {"panel"};
    manifest.pipeline_shader = "panel";
    manifest.pipeline_topology = "triangle_list";
    manifest.render_mode = element::RenderMode::OnDemand;
    return manifest;
}

element::ElementManifest continuous_manifest() {
    element::ElementManifest manifest = render_manifest();
    manifest.id = "Ticker";
    manifest.cpp_class = "app::Ticker";
    manifest.source = "ui/elements/Ticker.cpp";
    manifest.render_mode = element::RenderMode::Continuous;
    return manifest;
}

// A recording render element: logs every virtual call; `on_render` records the context it
// saw (commands presence, viewport, pixel size, frame) and can be scripted to fail, throw,
// call `request_render`, or mutate the bridge (the contract-violation half).
class RenderElement final : public element::CustomElement {
public:
    std::vector<std::string>* log = nullptr;
    bool fail_render = false;
    bool throw_render = false;
    bool request_on_render = false;
    bool mutate_on_render = false;
    element::ElementSceneHost* bridge = nullptr;
    ui::Node* node = nullptr;
    bool saw_commands = false;
    rhi::Rect saw_viewport{};
    rhi::Extent2D saw_pixels{};
    std::uint64_t saw_frame = 0;
    int render_calls = 0;

    std::expected<void, tessera::ui::boundary::Error>
    on_attach(element::CustomElementContext& context) override {
        if (log != nullptr) {
            log->push_back("attach:" + context.manifest().id);
        }
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_update(const element::CustomElementUpdate&) override {
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error> on_resize(rhi::Extent2D pixel_size) override {
        if (log != nullptr) {
            log->push_back("resize:" + std::to_string(pixel_size.width) + "x" +
                           std::to_string(pixel_size.height));
        }
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_render(element::CustomElementRenderContext& context) override {
        ++render_calls;
        if (log != nullptr) {
            log->push_back("render");
        }
        saw_commands = context.commands() != nullptr;
        saw_viewport = context.viewport();
        saw_pixels = context.pixel_size();
        saw_frame = context.frame().frame_index;
        if (request_on_render) {
            context.request_render();
        }
        if (mutate_on_render && bridge != nullptr && node != nullptr) {
            (void)bridge->update(*node, element::PropertyBag{}, context.frame());
        }
        if (throw_render) {
            throw std::runtime_error("render boom");
        }
        if (fail_render) {
            tessera::ui::boundary::Error error;
            error.code = "TEST_RENDER_FAILED";
            error.message = "scripted render failure";
            return std::unexpected(error);
        }
        if (context.commands() != nullptr) {
            context.commands()->draw(3);
        }
        return {};
    }

    element::EventResult on_event(const element::ElementEvent&,
                                  element::CustomEventDispatch&) override {
        return element::EventResult::Ignored;
    }

    void on_detach() override {
        if (log != nullptr) {
            log->push_back("detach");
        }
    }
};

std::unique_ptr<element::CustomElement> make_render_element() {
    return std::make_unique<RenderElement>();
}

// A PaintSink double that records every call it receives: `draw_texture` for the composite,
// `fill_rect` for the fallback. Fills are pure virtual on the base, so they are no-ops here
// that record their rect+color for structural assertions.
class RecordingSink final : public ui::paint::PaintSink {
public:
    struct Fill {
        rhi::Rect rect;
        rhi::Color color;
    };
    std::vector<ui::paint::TextureDraw> textures;
    std::vector<Fill> fills;

    void fill_rect(const rhi::Rect& rect, const rhi::Color& color) override {
        fills.push_back({rect, color});
    }
    void fill_rounded_rect(const rhi::Rect& rect, const rhi::Color& color, float) override {
        fills.push_back({rect, color});
    }
    // The base-class composite hook is a no-op by default: record it (the paint-cache replay
    // path does the same, storing the borrowed texture pointer by value).
    void draw_texture(const ui::paint::TextureDraw& draw) override {
        textures.push_back(draw);
    }
};

std::unique_ptr<element::CustomElement> make_render_panel() {
    return std::make_unique<RenderElement>();
}

std::unique_ptr<element::CustomElement> make_render_ticker() {
    return std::make_unique<RenderElement>();
}

struct Fixture {
    element::ElementRegistry registry;
    element::ElementManifest panel = render_manifest();
    element::ElementManifest ticker = continuous_manifest();
    element::testing::FakeContext fake{panel};
    element::ElementSceneHost bridge;
    std::unique_ptr<rhi::Device> device =
        tessera::rendering::null::create_null_device(rhi::DeviceDesc{});

    Fixture() {
        registry.register_element("Panel", &make_render_panel);
        registry.register_element("Ticker", &make_render_ticker);
        bridge.set_render_device(device.get());
    }

    [[nodiscard]] element::FrameInfo frame() {
        return fake.frame();
    }
    void advance() {
        fake.advance(1.0 / 60.0);
    }
    [[nodiscard]] RenderElement* element_for(ui::Node& node) {
        return static_cast<RenderElement*>(bridge.element(node));
    }
};

inline void set_box(ui::Node& node, float width, float height) {
    node.set_bounds({0.0f, 0.0f, width, height});
}

} // namespace custom_element_render_test

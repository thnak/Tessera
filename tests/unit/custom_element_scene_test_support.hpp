// SPDX-License-Identifier: MIT
//
// Shared fixtures for the custom-element scene suites (issue #1432 slice 2): the Gauge/Meter
// manifests, the recording element double and the bridge fixture. The lifecycle half
// (register/update/resize/keyed/detach/park) lives in custom_element_scene_tests.cpp; the
// independence/snapshot half in custom_element_scene_error_tests.cpp. Local harness
// (custom_element_test_support.hpp): no tessera_testing link (#454).

#pragma once

#include "custom_element_test_support.hpp"
#include "tessera/element/custom_element.hpp"
#include "tessera/element/element_host.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/element/testing/fake_context.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/dirty.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace custom_element_scene_test {

namespace element = tessera::element;
namespace ui = tessera::ui;
using namespace custom_element_test;

bool near(double a, double b) {
    return std::fabs(a - b) < 1e-9;
}

// The bridge slice's manifest: one float prop with a default, one string, so sparse bags validate.
element::ElementManifest gauge_manifest() {
    element::ElementManifest manifest;
    manifest.id = "Gauge";
    manifest.cpp_class = "app::Gauge";
    manifest.source = "ui/elements/Gauge.cpp";
    manifest.props = {
        {"intensity", element::PropType::Float, element::PropertyValue::floating(0.8), 0.0, 1.0},
        {"label", element::PropType::String, element::PropertyValue::text("main"), std::nullopt,
         std::nullopt},
    };
    manifest.shaders = {"gauge"};
    manifest.pipeline_shader = "gauge";
    manifest.pipeline_topology = "triangle_list";
    return manifest;
}

element::ElementManifest meter_manifest() {
    element::ElementManifest manifest = gauge_manifest();
    manifest.id = "Meter";
    manifest.cpp_class = "app::Meter";
    manifest.source = "ui/elements/Meter.cpp";
    return manifest;
}

// A recording element: logs every virtual call; `throw_update` arms the dispose path.
class RecordingElement final : public element::CustomElement {
public:
    std::vector<std::string>* log = nullptr;
    bool throw_update = false;
    std::string attached_id;
    element::CustomElementUpdate last_update{};
    std::vector<tessera::rendering::rhi::Extent2D> resizes;

    std::expected<void, tessera::ui::boundary::Error>
    on_attach(element::CustomElementContext& context) override {
        attached_id = context.manifest().id;
        if (log != nullptr) {
            log->push_back("attach:" + attached_id);
        }
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_update(const element::CustomElementUpdate& update) override {
        if (log != nullptr) {
            log->push_back("update");
        }
        if (throw_update) {
            throw std::runtime_error("update boom");
        }
        last_update = update;
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D pixel_size) override {
        if (log != nullptr) {
            log->push_back("resize:" + std::to_string(pixel_size.width) + "x" +
                           std::to_string(pixel_size.height));
        }
        resizes.push_back(pixel_size);
        return {};
    }

    element::EventResult on_event(const element::ElementEvent&,
                                  element::CustomEventDispatch&) override {
        return element::EventResult::Ignored;
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_render(element::CustomElementRenderContext&) override {
        if (log != nullptr) {
            log->push_back("render");
        }
        return {};
    }

    void on_detach() override {
        if (log != nullptr) {
            log->push_back("detach:" + attached_id);
        }
    }
};

std::vector<RecordingElement*> g_created;

std::unique_ptr<element::CustomElement> make_recording() {
    auto element_ptr = std::make_unique<RecordingElement>();
    g_created.push_back(element_ptr.get());
    return element_ptr;
}

element::PropertyBag gauge_props(double intensity) {
    element::PropertyBag bag;
    bag.set_float("intensity", intensity);
    return bag;
}

struct Fixture {
    element::ElementRegistry registry;
    element::ElementManifest gauge = gauge_manifest();
    element::ElementManifest meter = meter_manifest();
    element::testing::FakeContext fake{gauge};
    element::ElementSceneHost bridge;

    Fixture() {
        registry.register_element("Gauge", &make_recording);
        registry.register_element("Meter", &make_recording);
        g_created.clear();
    }

    [[nodiscard]] element::FrameInfo frame() {
        return fake.frame();
    }
    [[nodiscard]] RecordingElement* last_created() {
        return g_created.empty() ? nullptr : g_created.back();
    }
};

void set_box(ui::Node& node, float width, float height) {
    node.set_bounds({0.0f, 0.0f, width, height});
}

std::size_t occurrences(const std::vector<std::string>& log, const std::string& needle) {
    std::size_t hits = 0;
    for (const auto& entry : log) {
        if (entry.rfind(needle, 0) == 0) {
            ++hits;
        }
    }
    return hits;
}

bool counted(const std::vector<std::string>& log, const std::string& needle) {
    return occurrences(log, needle) == 1;
}

} // namespace custom_element_scene_test

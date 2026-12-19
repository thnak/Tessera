// SPDX-License-Identifier: MIT
//
// Custom native element CPU core (issue #1432 slice 5 split): the host doubles shared by the
// host suites — `FakeElement` (recording, switchable failure/throw modes), the attach-failure
// double, the sample manifest and the fixture. Split from custom_element_host_tests.cpp at the
// source-size limit; both host suites share it.

#pragma once

#include "custom_element_test_support.hpp"
#include "tessera/element/custom_element.hpp"
#include "tessera/element/element_host.hpp"
#include "tessera/element/event.hpp"
#include "tessera/element/manifest.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/property_value.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/snapshot.hpp"
#include "tessera/element/testing/fake_context.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace custom_element_host_test {

namespace element = tessera::element;
using namespace custom_element_test;

inline bool near(double a, double b) {
    return std::fabs(a - b) < 1e-9;
}

// The valid slice-1 manifest: scalar/vector/resource props, one typed event, input flags.
inline element::ElementManifest sample_manifest() {
    element::ElementManifest manifest;
    manifest.id = "Gauge";
    manifest.cpp_class = "app::Gauge";
    manifest.source = "ui/elements/Gauge.cpp";
    manifest.props = {
        {"intensity", element::PropType::Float, element::PropertyValue::floating(0.8), 0.0, 1.0},
        {"label", element::PropType::String, element::PropertyValue::text("main"), std::nullopt,
         std::nullopt},
        {"position", element::PropType::Vec3, element::PropertyValue::vec3({1.0f, 2.0f, 3.0f}),
         std::nullopt, std::nullopt},
        {"matrix", element::PropType::Mat4, std::nullopt, std::nullopt, std::nullopt},
        {"overlay", element::PropType::Texture, std::nullopt, std::nullopt, std::nullopt},
    };
    manifest.events = {{"select", {{"id", element::PropType::Int, false}}}};
    manifest.input = {element::InputKind::Pointer, element::InputKind::Key};
    manifest.focusable = true;
    manifest.semantics = {"image", "Gauge", "", "A gauge"};
    manifest.shaders = {"gauge"};
    manifest.pipeline_shader = "gauge";
    manifest.pipeline_topology = "triangle_list";
    return manifest;
}

inline element::PropertyBag full_props() {
    element::PropertyBag bag;
    bag.set_float("intensity", 0.5);
    bag.set_string("label", "alt");
    bag.set_vec3("position", {4.0f, 5.0f, 6.0f});
    bag.set_mat4("matrix", element::Mat4Value{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
    bag.set_resource("overlay", 42);
    return bag;
}

// A recording element: logs every virtual call, with switchable failure/throw modes.
class FakeElement final : public element::CustomElement {
public:
    std::vector<std::string> log;
    bool fail_attach = false;
    bool throw_update = false;
    bool throw_detach = false;
    bool throw_event = false;
    bool emit_on_event = false;
    double last_intensity = -1.0;
    std::string last_label;

    std::expected<void, tessera::ui::boundary::Error>
    on_attach(element::CustomElementContext& context) override {
        log.push_back("attach");
        attached_manifest_id = context.manifest().id;
        if (fail_attach) {
            return std::unexpected(
                tessera::ui::boundary::Error{"TEST_ATTACH_FAILED", "nope", {}, 0});
        }
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_update(const element::CustomElementUpdate& update) override {
        log.push_back("update");
        if (throw_update) {
            throw std::runtime_error("boom");
        }
        last_intensity = update.props->get_float("intensity");
        last_label = update.props->get_string("label");
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D pixel_size) override {
        log.push_back("resize:" + std::to_string(pixel_size.width) + "x" +
                      std::to_string(pixel_size.height));
        return {};
    }

    element::EventResult on_event(const element::ElementEvent&,
                                  element::CustomEventDispatch& dispatch) override {
        log.push_back("event");
        if (throw_event) {
            throw std::runtime_error("event boom");
        }
        if (emit_on_event) {
            dispatch.emit("select", {element::PropertyValue::integer(7)});
            dispatch.capture_pointer(3);
            dispatch.request_focus();
            dispatch.stop_propagation();
            return element::EventResult::Handled;
        }
        return element::EventResult::Ignored;
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_render(element::CustomElementRenderContext&) override {
        log.push_back("render");
        return {};
    }

    void on_detach() override {
        log.push_back("detach");
        if (throw_detach) {
            throw std::runtime_error("detach boom");
        }
    }

    element::CustomElementSnapshot snapshot() const override {
        element::CustomElementSnapshot snap = CustomElement::snapshot();
        snap.fields.push_back({"intensity", "float", std::to_string(last_intensity)});
        return snap;
    }

#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
    bool on_test_command(std::string_view name, const element::TestArgs& args) override {
        log.push_back("cmd:" + std::string(name));
        if (name == "ping") {
            saw_ping_args = element::test_arg(args, "n").has_value();
            return true;
        }
        return false;
    }
#endif

    std::uint32_t hit_test_part(float, float) const override {
        return 5;
    }

    std::string attached_manifest_id;
    bool saw_ping_args = false;
};

inline std::unique_ptr<element::CustomElement> make_fake() {
    return std::make_unique<FakeElement>();
}

inline std::unique_ptr<element::CustomElement> make_null() {
    return nullptr;
}

class AttachFailElement final : public element::CustomElement {
public:
    std::expected<void, tessera::ui::boundary::Error>
    on_attach(element::CustomElementContext&) override {
        return std::unexpected(tessera::ui::boundary::Error{"TEST_ATTACH", "cannot", {}, 0});
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_update(const element::CustomElementUpdate&) override {
        return {};
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D) override {
        return {};
    }
    element::EventResult on_event(const element::ElementEvent&,
                                  element::CustomEventDispatch&) override {
        return element::EventResult::Ignored;
    }
    std::expected<void, tessera::ui::boundary::Error>
    on_render(element::CustomElementRenderContext&) override {
        return {};
    }

    void on_detach() override {}
};

inline std::unique_ptr<element::CustomElement> make_attach_fail_element() {
    return std::make_unique<AttachFailElement>();
}

inline std::unique_ptr<element::CustomElement> make_throwing() {
    throw std::runtime_error("factory boom");
}

struct Fixture {
    element::ElementRegistry registry;
    element::ElementManifest manifest = sample_manifest();
    element::testing::FakeContext fake{manifest};
    element::ElementHost host{registry};

    Fixture() {
        registry.register_element(manifest.id, &make_fake);
    }

    bool attach_ok() {
        return host.attach(manifest, fake.context()).has_value();
    }
};

} // namespace custom_element_host_test

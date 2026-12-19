// SPDX-License-Identifier: MIT
//
// Shared fixtures for the custom-element input suites (issue #1432 slice 3): the input-rich
// manifests, the recording element double (every `ElementEvent` recorded, programmable
// result/requests/emissions, scripted `hit_test_part`) and the bridge/router fixture helpers.
// Local harness (custom_element_test_support.hpp): no tessera_testing link (#454).

#pragma once

#include "custom_element_test_support.hpp"
#include "tessera/element/custom_element.hpp"
#include "tessera/element/element_host.hpp"
#include "tessera/element/event.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/registry.hpp"
#include "tessera/element/scene/element_scene_host.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace custom_element_input_test {

namespace element = tessera::element;
namespace ui = tessera::ui;
using namespace custom_element_test;

bool near(double a, double b) {
    return std::fabs(a - b) < 1e-4;
}

// A recording element: logs every forwarded event with its local coords/part/frame, and can be
// scripted to return a result, issue recorder requests, emit custom events, or throw.
class InputElement final : public element::CustomElement {
public:
    struct RecordedEvent {
        ui::InputEventType type = ui::InputEventType::PointerMove;
        float local_x = 0.0f;
        float local_y = 0.0f;
        std::uint32_t part_id = 0;
        float input_x = 0.0f;
        float input_y = 0.0f;
        std::uint32_t pointer_id = 0;
        ui::KeyCode key = 0;
        std::uint32_t text_codepoint = 0;
        float dx = 0.0f;
        float dy = 0.0f;
        std::uint64_t frame_index = 0;
        double frame_now = 0.0;
    };

    std::vector<RecordedEvent> events;
    mutable std::vector<std::pair<float, float>> part_queries;
    element::EventResult next_result = element::EventResult::Ignored;
    std::vector<std::uint32_t> capture_on_event;
    std::vector<std::uint32_t> release_on_event;
    bool focus_on_event = false;
    bool prevent_default_on_event = false;
    bool stop_on_event = false;
    bool throw_on_event = false;
    std::vector<element::EmittedEvent> emit_on_event;
    std::uint32_t part_value = 0;
    bool throw_on_part = false;
    std::vector<std::string>* log = nullptr;

    std::expected<void, tessera::ui::boundary::Error>
    on_attach(element::CustomElementContext&) override {
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_update(const element::CustomElementUpdate&) override {
        return {};
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_resize(tessera::rendering::rhi::Extent2D) override {
        return {};
    }

    element::EventResult on_event(const element::ElementEvent& event,
                                  element::CustomEventDispatch& dispatch) override {
        if (throw_on_event) {
            throw std::runtime_error("event boom");
        }
        RecordedEvent recorded;
        recorded.type = event.event.type;
        recorded.local_x = event.local_x;
        recorded.local_y = event.local_y;
        recorded.part_id = event.part_id;
        recorded.input_x = event.event.x;
        recorded.input_y = event.event.y;
        recorded.pointer_id = event.event.pointer_id;
        recorded.key = event.event.key;
        recorded.text_codepoint = event.event.text_codepoint;
        recorded.dx = event.event.dx;
        recorded.dy = event.event.dy;
        recorded.frame_index = event.frame.frame_index;
        recorded.frame_now = event.frame.now_seconds;
        events.push_back(recorded);
        if (log != nullptr) {
            log->push_back("element");
        }
        for (const auto& [name, fields] : emit_on_event) {
            dispatch.emit(name, fields);
        }
        for (const std::uint32_t pointer_id : capture_on_event) {
            dispatch.capture_pointer(pointer_id);
        }
        for (const std::uint32_t pointer_id : release_on_event) {
            dispatch.release_pointer(pointer_id);
        }
        if (focus_on_event) {
            dispatch.request_focus();
        }
        if (prevent_default_on_event) {
            dispatch.prevent_default();
        }
        if (stop_on_event) {
            dispatch.stop_propagation();
        }
        return next_result;
    }

    std::expected<void, tessera::ui::boundary::Error>
    on_render(element::CustomElementRenderContext&) override {
        return {};
    }

    void on_detach() override {}

    std::uint32_t hit_test_part(float local_x, float local_y) const override {
        part_queries.push_back({local_x, local_y});
        if (throw_on_part) {
            throw std::runtime_error("part boom");
        }
        return part_value;
    }
};

// The manifest of the input suites: every input kind declared (gamepad included - it installs
// nothing), focusable, and a typed event schema covering scalar/vector/array fields. (A resource
// payload field cannot be declared: `validate_manifest` requires scalar/vector payload types.)
element::ElementManifest input_manifest() {
    element::ElementManifest manifest;
    manifest.id = "Pad";
    manifest.cpp_class = "app::Pad";
    manifest.source = "ui/elements/Pad.cpp";
    manifest.props = {
        {"intensity", element::PropType::Float, element::PropertyValue::floating(0.8), 0.0, 1.0},
    };
    manifest.events = {
        {"select", {{"id", element::PropType::Int, false}, {"at", element::PropType::Vec3, false}}},
        {"burst", {{"values", element::PropType::Int, true}}},
        {"mix",
         {{"note", element::PropType::String, false},
          {"tags", element::PropType::String, true},
          {"count", element::PropType::Int, false}}},
        {"ping", {}},
    };
    manifest.input = {element::InputKind::Pointer, element::InputKind::Wheel,
                      element::InputKind::Key, element::InputKind::Text,
                      element::InputKind::Gamepad};
    manifest.focusable = true;
    manifest.shaders = {"pad"};
    manifest.pipeline_shader = "pad";
    manifest.pipeline_topology = "triangle_list";
    return manifest;
}

std::vector<InputElement*> g_created;

std::unique_ptr<element::CustomElement> make_input_element() {
    auto created = std::make_unique<InputElement>();
    g_created.push_back(created.get());
    return created;
}

using EventScript = element::EmittedEvent;

EventScript emit(std::string name, std::vector<element::PropertyValue> fields) {
    return {std::move(name), std::move(fields)};
}

element::PropertyBag full_props() {
    element::PropertyBag bag;
    bag.set_float("intensity", 0.5);
    return bag;
}

struct InputFixture {
    element::ElementRegistry registry;
    element::ElementManifest manifest = input_manifest();
    element::ElementSceneHost bridge;

    InputFixture() {
        registry.register_element("Pad", &make_input_element);
        g_created.clear();
    }

    [[nodiscard]] InputElement* last_created() {
        return g_created.empty() ? nullptr : g_created.back();
    }
    [[nodiscard]] element::FrameInfo frame(std::uint64_t index = 3, double now = 1.5) {
        element::FrameInfo frame;
        frame.now_seconds = now;
        frame.frame_index = index;
        return frame;
    }
    [[nodiscard]] std::expected<void, tessera::ui::boundary::Error> register_pad(ui::Node& node) {
        return bridge.register_element(node, registry, manifest, full_props(), frame());
    }
};

void set_box(ui::Node& node, float x, float y, float width, float height) {
    node.set_bounds({x, y, width, height});
}

// A two-node scene: root 300x200 at the origin, child at (20,20) sized 100x60 - the canvas
// pointer fixture's geometry, so node-local expectations match the #1704 precedent.
struct Scene {
    ui::Node root{1};
    ui::Node* child = nullptr;

    Scene() {
        root.set_bounds({0, 0, 300, 200});
        child = &root.add_child(std::make_unique<ui::Node>(2));
        child->set_bounds({20, 20, 100, 60});
    }
};

ui::InputEvent pointer(ui::InputEventType type, float x, float y, std::uint32_t pointer_id = 0) {
    ui::InputEvent input;
    input.type = type;
    input.x = x;
    input.y = y;
    input.pointer_id = pointer_id;
    return input;
}

ui::InputEvent key_event(ui::InputEventType type, ui::KeyCode code) {
    ui::InputEvent input;
    input.type = type;
    input.key = code;
    return input;
}

ui::InputEvent text_event(std::uint32_t codepoint) {
    ui::InputEvent input;
    input.type = ui::InputEventType::Text;
    input.text_codepoint = codepoint;
    return input;
}

// Scene-level dispatch helpers (the thunk path without a router): build the scene event and run
// capture/target/bubble to the child, exactly like `dispatch_event_to` does.
bool dispatch_to_child(Scene& scene, ui::EventType type, float scene_x = 50.0f,
                       float scene_y = 40.0f) {
    ui::Event event;
    event.type = type;
    event.x = scene_x;
    event.y = scene_y;
    return ui::dispatch_event_to(*scene.child, event);
}

void user_binding(void* context, const ui::Event&) {
    ++*static_cast<int*>(context);
}

void order_binding(void* context, const ui::Event&) {
    static_cast<std::vector<std::string>*>(context)->push_back("user");
}

int count_type(ui::EventType type, const InputElement& element) {
    int hits = 0;
    for (const auto& recorded : element.events) {
        const bool match =
            (type == ui::EventType::PointerDown &&
             recorded.type == ui::InputEventType::PointerDown) ||
            (type == ui::EventType::PointerMove &&
             recorded.type == ui::InputEventType::PointerMove) ||
            (type == ui::EventType::PointerUp && recorded.type == ui::InputEventType::PointerUp) ||
            (type == ui::EventType::PointerCancel &&
             recorded.type == ui::InputEventType::PointerCancel) ||
            (type == ui::EventType::Wheel && recorded.type == ui::InputEventType::Wheel) ||
            (type == ui::EventType::KeyDown && recorded.type == ui::InputEventType::KeyDown) ||
            (type == ui::EventType::KeyUp && recorded.type == ui::InputEventType::KeyUp) ||
            (type == ui::EventType::Text && recorded.type == ui::InputEventType::Text);
        if (match) {
            ++hits;
        }
    }
    return hits;
}

} // namespace custom_element_input_test

// SPDX-License-Identifier: MIT

#include "navigator_harness.hpp"
#include "stb_image_write.h"
#include "tessera/appfw/view_transition_host.hpp"

#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#ifndef TESSERA_SAMPLE_FONT
#define TESSERA_SAMPLE_FONT "tests/fixtures/fonts/NotoSans-Regular.ttf"
#endif

namespace nav_demo {

using tessera::app::CapturedFrame;
using tessera::app::WindowHost;
using tessera::ui::InputEvent;
using tessera::ui::InputEventType;
using tessera::ui::Node;

namespace {

tessera::appfw::RouteDef page(std::string id, std::string path) {
    tessera::appfw::RouteDef route;
    route.id = std::move(id);
    route.path = std::move(path);
    return route;
}

InputEvent pointer(InputEventType type, float x, float y) {
    InputEvent event;
    event.type = type;
    event.x = x;
    event.y = y;
    event.pointer_id = 0;
    event.pointer_kind = tessera::ui::PointerKind::Mouse;
    event.button = tessera::ui::PointerButton::Left;
    event.is_primary = true;
    return event;
}

// The window loop offers no frame-boundary hook for the controller yet (samples/notes commits in a
// wrapper); committing at the start of each frame is the same instant for an input-driven change.
void commit_routes(void* user) {
    (void)static_cast<Routing*>(user)->controller.commit();
}

// The `index`th element of `kind` in document order, or null.
Node* nth_kind(Node& node, std::string_view kind, int& index) {
    if (node.element_kind() == kind && index-- == 0) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (Node* found = nth_kind(*child, kind, index)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

Routing::Routing(tessera::ui::UpdateScheduler& scheduler)
    : table(make_table()),
      controller(table, scheduler),
      router(controller, scheduler) {
    (void)services.provide<tessera::appfw::RouterService>(router);
    (void)services.freeze();
    (void)controller.push("/");
    (void)controller.commit(); // the baseline: no transition from an unknown screen
}

tessera::appfw::RouteTable Routing::make_table() {
    tessera::appfw::RouteTableConfig config;
    config.routes.push_back(page("home", "/"));
    config.routes.push_back(page("a", "/a"));
    config.routes.push_back(page("b", "/b"));
    config.routes.push_back(page("c", "/c"));
    config.routes.push_back(page("not_found", "/not-found"));
    config.not_found_route = "not_found";
    config.initial_route = "home";
    config.max_path_segments = 8;
    config.max_params = 4;
    auto created = tessera::appfw::RouteTable::create(std::move(config));
    if (!created) {
        std::cerr << "navigator: the route table is invalid\n";
        std::exit(1);
    }
    return std::move(*created);
}

tessera::ui::style::CompiledStyleSheet sheet() {
    return tessera::ui::style::compile_stylesheet(R"(
View { display: flex; flex-direction: column; }
.shell { width: 420px; height: 560px; background-color: #0f1623; }
.screen { width: 420px; height: 560px; padding: 20px; }
.heading { font-size: 28px; color: #f4f1ea; margin-bottom: 16px; }
.card { flex-direction: row; width: 380px; height: 96px; margin-bottom: 12px; padding: 8px; border-radius: 12px; background-color: #1b2536; }
.thumb { width: 80px; height: 80px; border-radius: 8px; }
.meta { margin-left: 14px; justify-content: center; }
.name { align-self: flex-start; font-size: 20px; color: #f4f1ea; }
.sub { font-size: 13px; color: #8da0bd; margin-top: 4px; }
.thumb-a { background-color: #1fb58a; }
.thumb-b { background-color: #ef7d57; }
.thumb-c { background-color: #3c6fd1; }
.detail { background-color: #0f1623; }
.banner { width: 380px; height: 220px; border-radius: 14px; }
.headline { align-self: flex-start; font-size: 34px; color: #f4f1ea; margin-top: 16px; }
.body { width: 380px; font-size: 14px; color: #8da0bd; margin-top: 8px; }
.actions { width: 380px; flex-direction: row; margin-top: 28px; justify-content: space-between; align-items: center; }
.back { width: 96px; height: 40px; border-radius: 8px; background-color: #2563eb; color: #ffffff; }
.next { flex-direction: row; align-items: center; padding: 8px; border-radius: 12px; background-color: #1b2536; }
.chip { width: 56px; height: 56px; border-radius: 8px; }
.nexttext { font-size: 15px; color: #f4f1ea; margin-left: 12px; }
)");
}

tessera::app::WindowOptions options(tessera::runtime::Clock* clock, bool visible) {
    tessera::app::WindowOptions result;
    result.title = "Tessera navigator";
    result.width = kWidth;
    result.height = kHeight;
    result.visible = visible;
    result.validation = g_validate;
    if (g_no_groups) {
        result.runtime.view_transition_max_shared_elements = 0;
    }
    result.vsync = true;
    result.font_path = TESSERA_SAMPLE_FONT;
    result.blocking_font_load = !visible; // scripted runs pump frame by frame
    result.view_transition_clock = clock;
    return result;
}

void connect(WindowHost& host, Routing& routing) {
    if (!g_no_transition) {
        routing.router.attach_view_transitions(
            host.services().find<tessera::appfw::ViewTransitionHost>());
    }
    host.set_frame_hook(&commit_routes, &routing);
}

bool pump_present(WindowHost& host) {
    const std::uint32_t before = host.stats().presented;
    for (int attempt = 0; attempt < 200; ++attempt) {
        (void)host.pump_once();
        if (host.stats().presented > before) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    return false;
}

void click_first_card(WindowHost& host, Node& root) {
    int index = 1;
    Node* title = nth_kind(root, "Text", index);
    if (title == nullptr) {
        return;
    }
    const auto box = title->world_bounds();
    // Input arrives in window pixels; the scene is laid out in logical ones.
    const float scale = host.stats().device_scale > 0.0F ? host.stats().device_scale : 1.0F;
    const float x = (box.x + box.width * 0.5F) * scale;
    const float y = (box.y + box.height * 0.5F) * scale;
    (void)host.post_input(pointer(InputEventType::PointerDown, x, y));
    (void)host.post_input(pointer(InputEventType::PointerUp, x, y));
}

double changed_share(const CapturedFrame& left, const CapturedFrame& right) {
    if (left.rgba.size() != right.rgba.size() || left.rgba.empty()) {
        return 0.0;
    }
    std::size_t changed = 0;
    const std::size_t pixels = left.rgba.size() / 4;
    for (std::size_t i = 0; i < pixels; ++i) {
        int delta = 0;
        for (std::size_t channel = 0; channel < 3; ++channel) {
            const int a = left.rgba[i * 4 + channel];
            const int b = right.rgba[i * 4 + channel];
            delta += a > b ? a - b : b - a;
        }
        changed += delta > 24 ? 1U : 0U;
    }
    return static_cast<double>(changed) / static_cast<double>(pixels);
}

void click_at(WindowHost& host, float x, float y) {
    const float scale = host.stats().device_scale > 0.0F ? host.stats().device_scale : 1.0F;
    x *= scale;
    y *= scale;
    (void)host.post_input(pointer(InputEventType::PointerDown, x, y));
    (void)host.post_input(pointer(InputEventType::PointerUp, x, y));
}

bool write_png(const std::string& path, const CapturedFrame& frame) {
    // The frame target keeps the swapchain's channel order; PNG wants RGBA.
    std::vector<std::uint8_t> rgba = frame.rgba;
    for (std::size_t i = 0; frame.bgra && i + 3 < rgba.size(); i += 4) {
        std::swap(rgba[i], rgba[i + 2]);
    }
    return stbi_write_png(path.c_str(), static_cast<int>(frame.width),
                          static_cast<int>(frame.height), 4, rgba.data(),
                          static_cast<int>(frame.width) * 4) != 0;
}

} // namespace nav_demo

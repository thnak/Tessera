// SPDX-License-Identifier: MIT
//
// The native window path of the behavior route (issue #1183): a real hidden platform window +
// Vulkan swapchain (WindowHost), a generated component tree whose library Buttons use
// `usePressFeedback`, and normalized input posted through `WindowHost::post_input`.
// `bind_behaviors` is the only wiring: the window's input hook attaches the behaviors (through the
// nested forwarding of #1174) and refreshes them after each batch.
// Skips when the platform has no window backend or presentation surface.

#include "Shell.hpp"
#include "tessera/app/behavior_host.hpp"
#include "tessera/app/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/accessibility/announcement_queue.hpp"
#include "tessera/ui/behavior/host_services.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <string>
#include <vector>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

namespace ui = tessera::ui;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_behavior: " << message << "\n";
    }
    return condition;
}

void collect_buttons(ui::Node& node, std::vector<ui::Node*>& out) {
    if (node.focusable() && node.role() == "button") {
        out.push_back(&node);
    }
    for (const auto& child : node.children()) {
        collect_buttons(*child, out);
    }
}

bool has_class(const ui::Node& node, const std::string& name) {
    const std::string classes = " " + std::string(node.class_name()) + " ";
    return classes.find(" " + name + " ") != std::string::npos;
}

ui::InputEvent pointer(ui::InputEventType type, const tessera::rendering::rhi::Rect& box) {
    ui::InputEvent event;
    event.type = type;
    event.x = box.x + box.width * 0.5f;
    event.y = box.y + box.height * 0.5f;
    event.pointer_id = 1;
    event.pointer_kind = ui::PointerKind::Mouse;
    event.button = ui::PointerButton::Left;
    event.is_primary = true;
    return event;
}

// Records what a bound component's behaviors are handed.
struct ServicesProbe {
    void attach_behaviors(ui::InputRouter& router) {
        services = ui::behavior::make_services(router);
    }
    void detach_behaviors() {}
    void tick_behaviors(double) {}
    ui::behavior::Services services;
};

} // namespace

int main() {
    ui::Node root{900};
    ui::UpdateScheduler scheduler;
    behavior_forward::Shell shell;
    shell.build(root);
    shell.mount();
    shell.attach_scheduler(scheduler);

    tessera::app::WindowOptions options;
    options.title = "Tessera app-window behavior";
    options.width = 360;
    options.height = 260;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    tessera::app::WindowHost host(
        root, ui::style::compile_stylesheet("View { padding: 4px; } Text { font-size: 14px; }"),
        options, &scheduler);
    if (!host.available()) {
        tessera::testing::out()
            << "app_window_behavior: skipped (no window backend or presentation surface)\n";
        shell.unmount();
        shell.detach_scheduler(scheduler);
        return 0;
    }
    int result = 0;
    {
        auto behaviors = tessera::app::bind_behaviors(host, shell);
        (void)host.run(1);
        std::vector<ui::Node*> buttons;
        collect_buttons(root, buttons);
        if (!expect(buttons.size() == 3, "the static and the two list Buttons exist") ||
            !expect(buttons[0]->world_bounds().width > 0.0f,
                    "the first frame laid the scene out")) {
            result = 1;
        } else {
            // Pointer press: the input hook refreshes the behavior and the next frame restyles.
            host.post_input(pointer(ui::InputEventType::PointerDown, buttons[0]->world_bounds()));
            (void)host.run(2);
            if (!expect(shell.child_2().beh_press_pressed(),
                        "a pointer press reached the Button's usePressFeedback through the pump") ||
                !expect(has_class(*buttons[0], "tbtn-pressed"),
                        "the pressed output restyled the Button")) {
                result = 2;
            }
            host.post_input(pointer(ui::InputEventType::PointerUp, buttons[0]->world_bounds()));
            (void)host.run(2);
            if (result == 0 &&
                !expect(!shell.child_2().beh_press_pressed(), "the release cleared the press")) {
                result = 3;
            }
            // A per-item Button of the nested list.
            host.post_input(pointer(ui::InputEventType::PointerDown, buttons[1]->world_bounds()));
            (void)host.run(2);
            if (result == 0 && !expect(has_class(*buttons[1], "tbtn-pressed"),
                                       "a list Button presses through the window too")) {
                result = 4;
            }
            host.post_input(pointer(ui::InputEventType::PointerUp, buttons[1]->world_bounds()));
            (void)host.run(2);
        }
    }
    if (result == 0) {
        // `useAnnounce` speaks through the window's queue, which the driver drains.
        ServicesProbe probe;
        auto binding = tessera::app::bind_behaviors(host, probe);
        namespace accessibility = tessera::ui::accessibility;
        if (!expect(probe.services.announcements == &host.announcements(),
                    "a real window hands its announcement queue to the behaviors")) {
            result = 5;
        } else {
            (void)probe.services.announcements->announce(accessibility::LiveChannel::Polite, "Hi");
            (void)host.run(1);
            if (!expect(host.announcements().empty(), "the window drained the queue")) {
                result = 6;
            }
        }
    }
    shell.unmount();
    shell.detach_scheduler(scheduler);
    if (result == 0) {
        tessera::testing::out() << "app_window_behavior: ok\n";
    }
    return result;
}

// SPDX-License-Identifier: MIT
//
// The caret with no app wiring (issue #1238): a window whose options name no caret policy blinks
// the field the input router focused, and idles again when focus leaves.

#include "tessera/app/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/text/edit_controller.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"

#include <chrono>
#include <thread>

namespace {

bool pump_present(tessera::app::WindowHost& host) {
    for (int attempt = 0; attempt < 400; ++attempt) {
        if (host.pump_once()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return false;
}

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_caret_default: " << message << "\n";
    }
    return condition;
}

void click(tessera::app::WindowHost& host, float x, float y) {
    const float scale = host.stats().device_scale > 0.0F ? host.stats().device_scale : 1.0F;
    for (const auto type :
         {tessera::ui::InputEventType::PointerDown, tessera::ui::InputEventType::PointerUp}) {
        tessera::ui::InputEvent event;
        event.type = type;
        event.button = tessera::ui::PointerButton::Left;
        event.is_primary = true;
        event.x = x * scale;
        event.y = y * scale;
        (void)host.post_input(event);
    }
}

} // namespace

int main() {
    tessera::ui::Node root(1);
    tessera::ui::Node& field = root.add_child(std::make_unique<tessera::ui::Node>(2));
    field.set_element_kind("View");
    field.set_class_name("field");
    field.set_focusable(true);
    tessera::ui::text::EditController editor;
    (void)editor.set_text("Hello");
    tessera::ui::text::TextInputRuntime runtime(editor);
    runtime.attach(&field);

    tessera::app::WindowOptions options;
    options.title = "Tessera default caret";
    options.width = 320;
    options.height = 200;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    options.blocking_font_load = true;
    tessera::app::WindowHost host(
        root, tessera::ui::style::compile_stylesheet(".field { width: 200px; height: 40px; }"),
        options);
    if (!host.available()) {
        tessera::testing::out()
            << "app_window_caret_default: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    if (!expect(pump_present(host), "the startup iteration presents") ||
        !expect(!host.caret_visible(), "no caret before focus")) {
        return 1;
    }
    click(host, 20.0F, 20.0F);
    (void)pump_present(host);
    if (!expect(host.caret_visible(), "a focused field shows the caret with no wiring")) {
        return 1;
    }
    click(host, 300.0F, 180.0F);
    (void)pump_present(host);
    if (!expect(!host.caret_visible(), "blurring hides it")) {
        return 1;
    }
    tessera::testing::out() << "app_window_caret_default: ok\n";
    return 0;
}

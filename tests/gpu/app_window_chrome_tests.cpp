// SPDX-License-Identifier: MIT
//
// The window driver's P1 chrome sequence (docs/specs/window-chrome-v1.md sections 5, 8.1 and 9)
// through a real hidden window and the Vulkan swapchain: `window.titleBar: "custom"` mounts the
// framework bar before the first frame and publishes its caption regions where the platform
// supports it, degrades to the system chrome (no bar, no regions, still presents) elsewhere, and
// the default configuration changes nothing. Skips when the platform has no window backend or
// presentation surface.

#include "tessera/app/window.hpp"
#include "tessera/app/window_chrome.hpp"
#include "tessera/hal/chrome.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <memory>
#include <utility>

#ifndef TESSERA_TEST_FONT
#error "TESSERA_TEST_FONT must point at the repository test font"
#endif

namespace {

using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_chrome: " << message << "\n";
    }
    return condition;
}

tessera::app::WindowOptions base_options(const char* title) {
    tessera::app::WindowOptions options;
    options.title = title;
    options.width = 360;
    options.height = 220;
    options.visible = false;
    options.font_path = TESSERA_TEST_FONT;
    return options;
}

Node& add_content(Node& root) {
    Node& label = root.add_child(std::make_unique<Node>(2));
    label.set_element_kind("Text");
    tessera::ui::PaintData data;
    data.kind = tessera::ui::PaintKind::Text;
    data.text = "Content";
    label.set_paint_data(std::move(data));
    return label;
}

} // namespace

int main() {
    // The default: nothing configured, so the OS owns the title bar and the scene is untouched.
    {
        Node root(1);
        add_content(root);
        tessera::app::WindowHost host(root, compile_stylesheet("Text { font-size: 16px; }"),
                                      base_options("Tessera chrome default"));
        if (!host.available()) {
            tessera::testing::out() << "app_window_chrome: skipped (no window backend)\n";
            return 0;
        }
        const auto stats = host.run(2);
        if (!expect(stats.presented >= 2, "the default window presents") ||
            !expect(host.host().window_chrome() == nullptr, "no bar without configuration") ||
            !expect(root.children().size() == 1, "the scene is untouched") ||
            !expect(host.window()->metrics().caption_region_count == 0,
                    "no caption regions without a custom bar")) {
            return 1;
        }
    }

    // `custom`: mounted before the first frame where supported, degraded elsewhere.
    {
        Node root(1);
        Node& content = add_content(root);
        tessera::app::WindowOptions options = base_options("Tessera chrome custom");
        options.title_bar = tessera::TitleBarMode::Custom;
        tessera::app::ChromeRecord record;
        record.background = {16, 20, 24};
        record.foreground = {230, 230, 230};
        record.scheme = tessera::hal::ChromeScheme::Dark;
        options.chrome = record;
        tessera::app::WindowHost host(root, compile_stylesheet("Text { font-size: 16px; }"),
                                      options);
        if (!expect(host.available(), "the custom-title-bar window is available")) {
            return 2;
        }
        const auto stats = host.run(3);
        if (!expect(stats.presented >= 3, "the custom window presents")) {
            return 3;
        }
        const bool supported = tessera::hal::platform_supports_custom_title_bar();
        const auto* chrome = host.host().window_chrome();
        if (supported) {
            if (!expect(chrome != nullptr, "the bar is mounted where the platform supports it") ||
                !expect(root.children().size() == 2 && root.children()[0].get() == &chrome->bar(),
                        "the bar is the first child, before the content") ||
                !expect(content.bounds().y == tessera::app::kChromeHeight,
                        "the content area starts below the 32 px bar") ||
                !expect(host.window()->metrics().caption_region_count == 5,
                        "the caption regions are published to the platform window")) {
                return 4;
            }
        } else if (!expect(chrome == nullptr && root.children().size() == 1,
                           "an unsupported platform keeps the system chrome (no bar)") ||
                   !expect(host.window()->metrics().caption_region_count == 0,
                           "and publishes no caption regions")) {
            return 5;
        }
    }

    // A record with the system title bar: applied through the platform call, no bar, no regions.
    {
        Node root(1);
        add_content(root);
        tessera::app::WindowOptions options = base_options("Tessera chrome system");
        options.chrome = tessera::app::ChromeRecord{};
        tessera::app::WindowHost host(root, compile_stylesheet("Text { font-size: 16px; }"),
                                      options);
        if (!expect(host.available(), "the system-chrome window is available")) {
            return 6;
        }
        const auto stats = host.run(2);
        if (!expect(stats.presented >= 2, "the tinted system-chrome window presents") ||
            !expect(host.host().window_chrome() == nullptr, "a record alone mounts no bar")) {
            return 7;
        }
    }

    tessera::testing::out() << "app_window_chrome: ok\n";
    return 0;
}

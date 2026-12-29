// SPDX-License-Identifier: MIT
//
// `<Lottie>` on the native window path (#1323): a real hidden window and Vulkan swapchain, and the
// same component surface the generated base has. `bind_behaviors` is the only wiring: it lends the
// binding the window's paint slot, device and embedded assets. A paused and a finished animation
// present nothing; a playing one presents, and the frame target shows the square where the frame
// puts it. Skips when the platform has no window backend or presentation surface.

#include "tessera/app/behavior_host.hpp"
#include "tessera/app/window.hpp"
#include "tessera/app/window_capture.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/behavior/host_services.hpp"
#include "tessera/ui/lottie/lottie_binding.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <span>
#include <string>
#include <thread>

namespace {

namespace ui = tessera::ui;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_lottie: " << message << "\n";
    }
    return condition;
}

// What a generated base with one `<Lottie>` does.
struct Component {
    ui::lottie::LottieBinding lottie;
    int completed = 0;

    void build(ui::Node& root) {
        auto node = std::make_unique<ui::Node>(1);
        node->set_element_kind("View");
        node->set_class_name("anim");
        ui::Node& box = root.add_child(std::move(node));
        lottie.set_src("square.lottie.json");
        lottie.set_speed(4.0);
        lottie.on(
            ui::lottie::LottieEventKind::Complete,
            [](void* self) { ++static_cast<Component*>(self)->completed; }, this);
        lottie.build(box);
    }
    void attach_behaviors(ui::InputRouter& router) {
        lottie.attach(ui::behavior::make_services(router));
    }
    void tick_behaviors(double now_s) {
        lottie.tick(now_s);
    }
    void detach_behaviors() {
        lottie.detach();
    }
};

// Frames presented while the driver is pumped for `seconds`.
std::uint32_t pump_for(tessera::app::WindowHost& host, double seconds) {
    std::uint32_t presented = 0;
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(seconds);
    while (std::chrono::steady_clock::now() < end) {
        presented += host.pump_once() ? 1U : 0U;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return presented;
}

bool red_at(const tessera::app::CapturedFrame& frame, std::uint32_t x, std::uint32_t y) {
    const std::size_t at = (std::size_t{y} * frame.width + x) * 4U;
    const std::uint8_t red = frame.rgba[at + (frame.bgra ? 2U : 0U)];
    const std::uint8_t blue = frame.rgba[at + (frame.bgra ? 0U : 2U)];
    return red > 240 && blue < 16 && frame.rgba[at + 1] < 16;
}

} // namespace

int main() {
    std::ifstream in(TESSERA_LOTTIE_DIR "/square.lottie.json", std::ios::binary);
    const std::string document{std::istreambuf_iterator<char>(in),
                               std::istreambuf_iterator<char>()};
    const std::array<ui::assets::AssetEntry, 1> entries{
        {{"square.lottie.json", 0, static_cast<std::uint32_t>(document.size()),
          "application/lottie+json"}}};
    const ui::assets::AssetBundle assets(
        entries, std::as_bytes(std::span(document.data(), document.size())));

    ui::Node root{900};
    Component component;
    component.build(root);

    tessera::app::WindowOptions options;
    options.title = "Tessera app-window Lottie";
    options.width = 160;
    options.height = 120;
    options.visible = false;
    options.image_assets = &assets;
    options.font_path = TESSERA_TEST_FONT;
    tessera::app::WindowHost host(
        root, ui::style::compile_stylesheet(".anim { width: 64px; height: 64px; }"), options);
    if (!host.available()) {
        tessera::testing::out()
            << "app_window_lottie: skipped (no window backend or presentation surface)\n";
        return 0;
    }
    auto behaviors = tessera::app::bind_behaviors(host, component);
    static_cast<void>(host.run(2));
    static_cast<void>(pump_for(host, 0.2));

    bool ok = expect(!component.lottie.error(), "the embedded document decodes");
    ok = expect(pump_for(host, 0.3) == 0, "paused presents nothing") && ok;
    if (const auto frame = host.capture_frame_target()) {
        ok =
            expect(red_at(*frame, 13, 32) && !red_at(*frame, 50, 32), "the first frame is shown") &&
            ok;
    }

    component.lottie.set_playing(true);
    ok = expect(pump_for(host, 0.8) > 3, "playing presents frames") && ok;
    ok = expect(component.completed == 1, "onComplete once") && ok;
    ok = expect(pump_for(host, 0.3) == 0, "finished presents nothing") && ok;
    if (const auto frame = host.capture_frame_target()) {
        ok = expect(red_at(*frame, 50, 32) && !red_at(*frame, 13, 32), "the last frame is held") &&
             ok;
    }
    if (ok) {
        tessera::testing::out() << "app_window_lottie: ok\n";
    }
    return ok ? 0 : 1;
}

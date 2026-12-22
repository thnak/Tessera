// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/app/behavior_binding.hpp"
#include "tessera/app/host.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/input/key_bindings.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "web_host.hpp"
#include "web_platform.hpp"

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

// The web app driver (issue #1023, ADR-046): the browser counterpart of the Vulkan `WindowHost`. It
// runs the same `AppHost` frame (style, layout, animation, damage, paint) for one scene root, with
// the page's WebGPU device and canvas surface instead of a swapchain, `WebHost`'s normalized input
// queue instead of the window's, and the text, vector and glass stacks on that device. Emscripten
// only; the host-testable pieces it composes (`WebHost`, `backing_extent`) have their own tests.
//
// Without a WebGPU device (Node, a browser without WebGPU) it still runs the whole non-GPU frame:
// fonts are measured, the stylesheet resolves, layout runs and input is dispatched, so a Node check
// exercises the app logic and only the canvas is missing. `gpu()` says which case it is.
//
// Nothing blocks the UI thread (ADR-021): a command list is single-use, so each frame records a
// fresh one, submits it with `submit_async` and keeps at most two in flight, polled with
// `is_complete`. A frame that finds both in flight stays owed and asks for the next callback.

namespace tessera::app {

struct WebAppOptions {
    // CSS selector of the canvas the page created (tessera_web_host.js uses "#tessera-canvas").
    std::string canvas_selector = "#tessera-canvas";
    // Font files in the Emscripten file system (preloaded next to the page): the first is the
    // primary face, each further one another weight of the family.
    std::vector<std::string> font_paths;
    // Borrowed; must outlive the driver.
    const ui::assets::AssetBundle* vector_assets = nullptr;
    // As in WindowOptions: build the path texture cache for draw_path even without a bundle.
    bool path_resources = false;
    ui::UpdateScheduler* scheduler = nullptr;
    // Called once, after the host exists and before the first frame (themes, metrics).
    std::function<void(AppHost&)> configure_host;
    // Prefix of the one stderr line per submitted canvas frame the browser check counts.
    std::string log_prefix = "web_app";
};

struct WebAppStats {
    unsigned frames = 0;   // frame callbacks run
    unsigned events = 0;   // input events consumed
    unsigned presents = 0; // canvas frames submitted
};

class WebAppDriver {
public:
    // Null only when a font cannot be loaded. A missing or failing GPU degrades to the headless
    // mode described above instead of failing.
    [[nodiscard]] static std::unique_ptr<WebAppDriver>
    create(ui::Node& root, ui::style::CompiledStyleSheet sheet, WebAppOptions options,
           hal::web::WebHost& web, hal::web::WebPlatform& platform);
    ~WebAppDriver();
    WebAppDriver(const WebAppDriver&) = delete;
    WebAppDriver& operator=(const WebAppDriver&) = delete;

    // The `WebHost` frame step: input, loop tick, the host frame and, when something changed, one
    // canvas frame.
    hal::web::WebFrameResult run_frame(double now_seconds);

    [[nodiscard]] bool gpu() const;
    [[nodiscard]] const WebAppStats& stats() const;
    [[nodiscard]] AppHost& host();

    // The behavior seam, the web counterpart of `WindowHost` (issue #1200): the pump's router, and
    // the hook run after each consumed input batch with the accelerators that fired; null clears
    // it. Use `bind_behaviors` below. The driver also tells the page which chords the router's
    // accelerator table owns, so `WebHost::on_key` can cancel the browser default for them.
    [[nodiscard]] ui::InputRouter& input_router();
    using InputHook = void (*)(void* user, ui::InputRouter&, std::span<const ui::BindingId> fired);
    void set_input_hook(InputHook hook, void* user = nullptr);
    // The per-frame behavior hook (issue #1376): called once at the top of every frame with the
    // driver's clock, so a behavior deadline advances exactly as it does in `WindowHost`.
    using FrameTickHook = void (*)(void* user, double now_s);
    void set_frame_tick_hook(FrameTickHook hook, void* user = nullptr);
    // The behavior wake-deadline query (#1890): the earliest absolute runtime-clock instant a
    // behavior needs ticking, or infinity. Joined into the frame result's timer wait.
    using BehaviorDeadlineHook = double (*)(void* user);
    void set_behavior_deadline_hook(BehaviorDeadlineHook hook, void* user = nullptr);
    // The committed layout and the hook run after it, for behaviors that measure (`useOverflow`,
    // `useElementSize`), as in `WindowHost`. Use `bind_behaviors`.
    [[nodiscard]] const ui::layout::LayoutReadModel& layout_read_model() const;
    using PostLayoutHook = void (*)(void* user);
    void set_post_layout_hook(PostLayoutHook hook, void* user = nullptr);

private:
    struct Impl;
    explicit WebAppDriver(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

// Attaches a generated component's behaviors to the driver (`usePressFeedback`, `useHotkeys`, ...):
// attach now, refresh and run the hotkey callbacks after every input batch, detach on destruction.
// Declare it after the component and the driver.
template<class Component>
[[nodiscard]] HostBehaviorBinding<Component, WebAppDriver> bind_behaviors(WebAppDriver& driver,
                                                                          Component& component) {
    return HostBehaviorBinding<Component, WebAppDriver>(driver, component);
}

} // namespace tessera::app

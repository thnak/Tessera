// SPDX-License-Identifier: MIT

#include "tessera/hal/window.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/font_text_measurer.hpp"
#include "web_driver.hpp"
#include "web_gpu_stack.hpp"

#include <cmath>
#include <cstdio>
#include <utility>

namespace tessera::app {

namespace {

bool scene_dirty(const ui::Node& root) {
    return root.subtree_dirty() != ui::Dirty::Clean || root.dirty() != ui::Dirty::Clean;
}

// The headless measurer: the same faces the glyph renderer would draw, with no device involved.
std::shared_ptr<const ui::text::TextMeasurer> load_measurer(const WebAppOptions& options) {
    std::vector<ui::text::FontFace> faces;
    for (const std::string& path : options.font_paths) {
        auto loaded = ui::text::FontFace::load_from_file(path);
        if (!loaded) {
            std::fprintf(stderr, "%s: cannot load font %s: %s\n", options.log_prefix.c_str(),
                         path.c_str(), loaded.error().message.c_str());
            return nullptr;
        }
        faces.push_back(*loaded);
    }
    if (faces.empty()) {
        return nullptr;
    }
    return std::make_shared<ui::text::FontTextMeasurer>(faces);
}

} // namespace

struct WebAppDriver::Impl {
    WebAppOptions options;
    hal::web::WebHost& web;
    hal::web::WebPlatform& platform;
    ui::Node& root;
    runtime::ManualClock clock;
    std::pair<WebAppDriver::FrameTickHook, void*> frame_tick_hook{};
    std::pair<WebAppDriver::BehaviorDeadlineHook, void*> behavior_deadline_hook{};
    runtime::RuntimeLoop loop{clock};
    ui::InputPump pump;
    std::unique_ptr<WebGpuStack> gpu;
    std::unique_ptr<AppHost> host;
    WebAppStats stats;
    bool auto_focus_applied = false;
    bool started = false;
    float device_scale = 1.0F;

    Impl(WebAppOptions opts, hal::web::WebHost& host_ref, hal::web::WebPlatform& platform_ref,
         ui::Node& scene_root)
        : options(std::move(opts)),
          web(host_ref),
          platform(platform_ref),
          root(scene_root) {}

    void apply_auto_focus() {
        ui::FocusManager& focus = pump.router().focus_manager();
        focus.set_root(root);
        focus.sync_focus_trap(root);
        if (!auto_focus_applied) {
            auto_focus_applied = true;
            if (focus.apply_auto_focus(root)) {
                loop.mark_render_dirty();
            }
        }
    }

    // The page's size in CSS pixels and its device pixel ratio; the host follows both.
    void follow_metrics() {
        const hal::web::WebSurfaceMetrics& metrics = web.metrics();
        device_scale = metrics.device_pixel_ratio > 0.0F ? metrics.device_pixel_ratio : 1.0F;
        if (metrics.width > 0.0F && metrics.height > 0.0F) {
            host->resize(metrics.width, metrics.height, device_scale);
        }
        if (gpu != nullptr) {
            gpu->set_device_scale(device_scale);
        }
        loop.mark_render_dirty();
    }

    // The page asks this synchronously from the DOM handler, before the frame that dispatches the
    // event: does an app accelerator own this chord? Then the browser default is cancelled.
    static bool claims_key(void* user, const ui::InputEvent& key_down) {
        return static_cast<Impl*>(user)->pump.router().accelerators().matches(key_down);
    }

    void drain_input() {
        ui::InputEvent event;
        while (web.input_queue().pop(event)) {
            ++stats.events;
            (void)pump.queue().push(event);
        }
        // The double-tap zoom default follows the host's reduced-motion preference (issue #1861).
        pump.set_reduced_motion(host->reduced_motion());
        pump.pump(root, loop);
        // Time-driven gesture recognizers (a held long press, #1328) advance on the same clock
        // the web input translation stamps events with, so a stationary hold fires there too.
        pump.tick(clock.now_seconds());
        if (scene_dirty(root)) {
            loop.mark_render_dirty();
        }
    }
};

WebAppDriver::WebAppDriver(std::unique_ptr<Impl> impl)
    : impl_(std::move(impl)) {}
namespace {

hal::web::WebFrameResult frame_step(void* user, double now_seconds) {
    return static_cast<WebAppDriver*>(user)->run_frame(now_seconds);
}

} // namespace

WebAppDriver::~WebAppDriver() {
    // The page's host and platform outlive the driver; they must not call into a destroyed frame
    // step or accelerator table.
    impl_->platform.set_frame_step(nullptr, nullptr);
    impl_->web.set_key_claim(nullptr, nullptr);
}

std::unique_ptr<WebAppDriver> WebAppDriver::create(ui::Node& root,
                                                   ui::style::CompiledStyleSheet sheet,
                                                   WebAppOptions options, hal::web::WebHost& web,
                                                   hal::web::WebPlatform& platform) {
    auto impl = std::make_unique<Impl>(std::move(options), web, platform, root);
    Impl& s = *impl;
    std::shared_ptr<const ui::text::TextMeasurer> measurer = load_measurer(s.options);
    if (measurer == nullptr) {
        return nullptr;
    }
    s.gpu = WebGpuStack::create(s.options);
    if (s.gpu != nullptr) {
        measurer = s.gpu->measurer();
    }
    HostConfig config;
    const hal::web::WebSurfaceMetrics& metrics = web.metrics();
    if (metrics.width > 0.0F && metrics.height > 0.0F) {
        config.width = metrics.width;
        config.height = metrics.height;
    }
    s.device_scale = metrics.device_pixel_ratio > 0.0F ? metrics.device_pixel_ratio : 1.0F;
    config.dpi_scale = s.device_scale;
    config.scroll_platform = ui::current_scroll_platform();
    config.text_measurer = std::move(measurer);
    s.pump.set_scroll_physics(ui::scroll_physics_profile(config.scroll_platform));
    s.host = std::make_unique<AppHost>(root, std::move(sheet), s.loop, config);
    // The gesture pipeline is on for web apps too (issue #1328), driven by drain_input().
    s.pump.enable_gestures();
    // Overlays see input first: Escape and back dismiss, a press outside closes popovers.
    s.pump.set_input_filter(
        [](void* user, ui::Node&, const ui::InputEvent& event) {
            return static_cast<AppHost*>(user)->handle_overlay_input(event);
        },
        s.host.get());
    s.host->attach_escape_default(s.pump.router());
    web.set_key_claim(&Impl::claims_key, &s);
    if (s.options.scheduler != nullptr) {
        s.host->set_update_scheduler(s.options.scheduler);
    }
    if (s.options.configure_host) {
        s.options.configure_host(*s.host);
    }
    if (s.gpu != nullptr) {
        s.gpu->set_device_scale(s.device_scale);
    }
    // Startup is a frame cause: the scene has no dirty flags until the first layout.
    s.loop.mark_render_dirty();
    auto driver = std::unique_ptr<WebAppDriver>(new WebAppDriver(std::move(impl)));
    // The HostPumped platform drives this driver's frame step from the browser's rAF callback.
    platform.set_frame_step(&frame_step, driver.get());
    return driver;
}

hal::web::WebFrameResult WebAppDriver::run_frame(double now_seconds) {
    Impl& s = *impl_;
    ++s.stats.frames;
    // The first callback's timestamp is the page's age, not a frame time: it advances the clock but
    // gives the animations no elapsed time.
    const double step = s.started ? now_seconds - s.clock.now_seconds() : 0.0;
    const double advance = now_seconds - s.clock.now_seconds();
    if (advance > 0.0) {
        s.clock.advance(advance);
    }
    s.started = true;
    if (s.web.take_resize()) {
        s.follow_metrics();
    }
    s.drain_input();
    if (s.frame_tick_hook.first != nullptr) {
        s.frame_tick_hook.first(s.frame_tick_hook.second, s.clock.now_seconds());
    }
    const double behavior_deadline =
        s.behavior_deadline_hook.first != nullptr
            ? s.behavior_deadline_hook.first(s.behavior_deadline_hook.second)
            : runtime::kNoDeadline;
    if (behavior_deadline <= s.clock.now_seconds()) {
        s.loop.mark_render_dirty(); // a due behavior deadline lands in this frame
    }

    hal::web::WebFrameResult result;
    if (std::isfinite(behavior_deadline)) {
        const double wait = behavior_deadline - s.clock.now_seconds();
        result.timer_wait_seconds = wait > 0.0 ? wait : 0.0;
    }
    const runtime::RuntimeTick tick = s.loop.tick();
    const bool painting = s.gpu != nullptr && !s.gpu->failed();
    if (tick.should_render) {
        if (painting && !s.gpu->has_capacity()) {
            // The GPU is behind: nothing was consumed, so the frame stays owed and a due timer asks
            // for the next callback instead of waiting for a wake that may never come.
            result.timer_wait_seconds = 0.0;
            result.tick = tick;
            result.tick.idle = false;
            return result;
        }
        const HostFrame frame = s.host->begin_frame(step > 0.0 ? step : 0.0, tick.alpha);
        s.apply_auto_focus();
        const bool has_damage = !frame.render.redraw_plan.scissors.empty();
        if (painting && (frame.frame_due || has_damage || frame.render.full_redraw)) {
            if (s.gpu->paint(*s.host, s.web.metrics())) {
                ++s.stats.presents;
                const hal::web::WebSurfaceExtent extent = s.gpu->last_extent();
                std::fprintf(stderr, "%s: canvas frame %u at %ux%u scale %.2f\n",
                             s.options.log_prefix.c_str(), s.stats.presents, extent.width,
                             extent.height, static_cast<double>(s.device_scale));
            }
        }
        s.host->end_frame();
        s.loop.clear_render_dirty();
    }
    result.tick = s.loop.tick();
    return result;
}

bool WebAppDriver::gpu() const {
    return impl_->gpu != nullptr;
}

const WebAppStats& WebAppDriver::stats() const {
    return impl_->stats;
}

AppHost& WebAppDriver::host() {
    return *impl_->host;
}

ui::InputRouter& WebAppDriver::input_router() {
    return impl_->pump.router();
}

void WebAppDriver::set_input_hook(InputHook hook, void* user) {
    impl_->pump.set_post_dispatch(hook, user);
}

void WebAppDriver::set_frame_tick_hook(FrameTickHook hook, void* user) {
    impl_->frame_tick_hook = {hook, user};
}

void WebAppDriver::set_behavior_deadline_hook(BehaviorDeadlineHook hook, void* user) {
    impl_->behavior_deadline_hook = {hook, user};
}

const ui::layout::LayoutReadModel& WebAppDriver::layout_read_model() const {
    return impl_->host->layout_read_model();
}

void WebAppDriver::set_post_layout_hook(PostLayoutHook hook, void* user) {
    impl_->host->set_post_layout_hook(hook, user);
}

} // namespace tessera::app

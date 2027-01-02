// SPDX-License-Identifier: MIT
//
// ADR-139 view transitions on AppHost (element-transitions-v1 sections 4-8, issue #1811):
// environment refresh, the split update/capture lifecycle inside begin_frame, shared-element
// metadata capture through the host style provider, and the diagnostics sink.

#include "host_impl.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/ui/animation/shared_element.hpp"
#include "tessera/ui/animation/view_transition.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstdint>
#include <string>
#include <utility>

namespace tessera::app {
namespace {

void log_view_transition_skip(void* context, ui::animation::ViewTransitionSkipReason reason,
                              std::uint64_t requested_bytes, std::uint64_t limit_bytes) {
    if (context == nullptr) {
        return;
    }
    auto* logger = static_cast<diagnostics::Logger*>(context);
    if (!logger->enabled(diagnostics::LogLevel::Warn, diagnostics::LogCategory::App)) {
        return;
    }
    std::string message = "TESSERA_VT_SKIP: ";
    message += ui::animation::view_transition_skip_reason_name(reason);
    message += " requested=";
    message += std::to_string(requested_bytes);
    message += " limit=";
    message += std::to_string(limit_bytes);
    (void)logger->log(diagnostics::LogLevel::Warn, diagnostics::LogCategory::App,
                      std::move(message));
}

void log_shared_diagnostic(void* context, std::string_view code, std::string_view name) {
    if (context == nullptr) {
        return;
    }
    auto* logger = static_cast<diagnostics::Logger*>(context);
    if (!logger->enabled(diagnostics::LogLevel::Warn, diagnostics::LogCategory::App)) {
        return;
    }
    std::string message(code);
    if (!name.empty()) {
        message += ": ";
        message += name;
    }
    (void)logger->log(diagnostics::LogLevel::Warn, diagnostics::LogCategory::App,
                      std::move(message));
}

} // namespace

void AppHost::Impl::update_view_transition_environment() {
    ui::animation::ViewTransitionEnvironment env;
    env.width = config.width;
    env.height = config.height;
    env.dpi_scale = config.dpi_scale;
    env.visible = view_transition_visible_;
    env.has_pointer = view_transition_has_pointer_;
    env.pointer_x = view_transition_pointer_x_;
    env.pointer_y = view_transition_pointer_y_;
    env.reduced_motion = reduced_motion;
    env.battery_saver = config.skip_animations;
    env.low_power = config.low_power;
    env.max_texture_bytes =
        static_cast<std::uint64_t>(config.view_transition_max_mb) * 1024ull * 1024ull;
    env.bytes_per_pixel = 4;
    env.max_shared_elements = config.view_transition_max_shared_elements;
    view_transition.set_environment(env);
}

void AppHost::Impl::capture_shared_thunk(void* context, ui::animation::SharedElementSnapshot& out) {
    auto* state = static_cast<Impl*>(context);
    if (state == nullptr || state->provider == nullptr) {
        out = {};
        return;
    }
    state->ensure_cascade();
    ui::animation::SharedElementStyleSource styles;
    styles.context = state;
    styles.resolve = [](void* source, const ui::Node& node) -> const ui::style::ComputedStyle& {
        auto* host = static_cast<Impl*>(source);
        return host->provider->resolve(node);
    };
    ui::animation::SharedElementCaptureOptions options;
    options.window_width = state->config.width;
    options.window_height = state->config.height;
    out = ui::animation::capture_shared_elements(state->root, styles, options);
}

void AppHost::Impl::shared_diag_thunk(void* context, std::string_view code, std::string_view name) {
    log_shared_diagnostic(context, code, name);
}

void AppHost::Impl::skip_diag_thunk(void* context, ui::animation::ViewTransitionSkipReason reason,
                                    std::uint64_t bytes, std::uint64_t limit) {
    log_view_transition_skip(context, reason, bytes, limit);
}

bool AppHost::Impl::begin_view_transition_phase(double dt) {
    if (config.view_transition_clock != nullptr) {
        view_transition_time = config.view_transition_clock->now_seconds();
    } else {
        view_transition_time += dt;
    }
    update_view_transition_environment();
    const bool pending = view_transition.begin_update(view_transition_time);
    view_transition_began_ = pending;
    if (pending && pipeline != nullptr) {
        // A change inside a startViewTransition update lands at once (section 3.7).
        pipeline->layout_motion().snap_next();
    }
    if (!pending) {
        // Also ticks while Idle: the controller consumes a skip that ended a composition between
        // frames (resize, hide, abort) into one full-damage frame, then clears it, so the frame
        // after a finished or skipped transition carries no damage and stays idle.
        view_transition.tick(view_transition_time);
    }
    const bool suppress = view_transition.consume_suppress_presence();
    if (pipeline != nullptr) {
        pipeline->set_suppress_presence(suppress);
    }
    const bool active = view_transition.needs_tick() ||
                        view_transition.state() != ui::animation::ViewTransitionState::Idle;
    view_transition_draw_ = pending || active || view_transition.full_damage();
    return pending;
}

void AppHost::Impl::commit_view_transition_phase(HostFrame& frame) {
    if (view_transition_began_) {
        view_transition_began_ = false;
        // The new image is a picture of the settled page. What the first layout reports back (a
        // `useElementSize`, and the state it drives) lands before it, as a browser's layout
        // effects run before it paints. Two rounds: the size, then what that layout moved.
        for (int round = 0; round < 2 && scheduler != nullptr && scheduler->flush().updated > 0;
             ++round) {
            layout_frame(frame, true);
            if (post_layout_hook.first != nullptr) {
                post_layout_hook.first(post_layout_hook.second);
            }
        }
        view_transition.commit_update(view_transition_time);
    }
    if (pipeline != nullptr) {
        pipeline->set_suppress_presence(false);
    }
    if (view_transition_draw_ || view_transition.needs_tick() || view_transition.full_damage()) {
        if (damage != nullptr) {
            damage->force_full_redraw();
        }
        loop.request_frame();
        loop.mark_render_dirty();
    }
    view_transition_draw_ = false;
}

ui::animation::ViewTransitionHandle
AppHost::start_view_transition(std::function<void()> update,
                               ui::animation::ViewTransitionSpec spec) {
    Impl& state = *impl_;
    state.update_view_transition_environment();
    state.view_transition.set_shared_element_capture(ui::animation::ViewTransitionSharedCapture{
        &state, &Impl::capture_shared_thunk,
        ui::animation::SharedElementDiagnosticSink{state.config.logger, &Impl::shared_diag_thunk}});
    state.view_transition.set_diagnostics(
        ui::animation::ViewTransitionDiagnostics{state.config.logger, &Impl::skip_diag_thunk});
    ui::animation::ViewTransitionHandle handle =
        state.view_transition.start(std::move(update), spec);
    state.loop.request_frame();
    state.loop.mark_render_dirty();
    return handle;
}

void AppHost::set_view_transition_capture_busy(bool busy) {
    impl_->view_transition.set_capture_busy(busy);
}

void AppHost::set_view_transition_window(bool visible, bool has_pointer, float pointer_x,
                                         float pointer_y) {
    Impl& state = *impl_;
    state.view_transition_visible_ = visible;
    state.view_transition_has_pointer_ = has_pointer;
    state.view_transition_pointer_x_ = pointer_x;
    state.view_transition_pointer_y_ = pointer_y;
}

void AppHost::tick_view_transition_hidden() {
    Impl& state = *impl_;
    state.view_transition_visible_ = false;
    state.update_view_transition_environment();
    if (state.config.view_transition_clock != nullptr) {
        state.view_transition_time = state.config.view_transition_clock->now_seconds();
    }
    state.view_transition.tick(state.view_transition_time);
    if (state.view_transition.full_damage()) {
        request_full_repaint();
    }
}

ui::animation::ViewTransitionController& AppHost::view_transitions() {
    return impl_->view_transition;
}

const ui::animation::ViewTransitionController& AppHost::view_transitions() const {
    return impl_->view_transition;
}

ui::Node& AppHost::root_node() {
    return impl_->root;
}

const ui::style::CompiledStyleSheet& AppHost::stylesheet() const {
    impl_->ensure_cascade();
    return impl_->sheet;
}

} // namespace tessera::app

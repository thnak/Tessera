// SPDX-License-Identifier: MIT

// ADR-139 host glue: the scheduler callbacks for generated presence state machines, the post-style
// settle rounds, and moving focus out of a subtree that just began exiting. Split out of host.cpp
// (at its line budget).

#include "host_impl.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/presence.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

namespace tessera::app {
namespace {

bool subtree_has_animation(const ui::animation::AnimationRuntime& runtime, const ui::Node& node) {
    for (const ui::animation::AnimationEntry& entry : runtime.entries()) {
        if (entry.target == node.id()) {
            return true;
        }
    }
    for (const auto& child : node.live_children()) {
        if (subtree_has_animation(runtime, *child)) {
            return true;
        }
    }
    return false;
}

bool presence_animating_thunk(void* context, const ui::Node& root) {
    return subtree_has_animation(*static_cast<ui::animation::AnimationRuntime*>(context), root);
}

void diagnostic_thunk(void* context, const char* code) {
    if (context == nullptr || code == nullptr) {
        return;
    }
    (void)static_cast<diagnostics::Logger*>(context)->log(diagnostics::LogLevel::Warn,
                                                          diagnostics::LogCategory::App, code);
}

// True when `node` is `ancestor` or inside its subtree.
bool inside(const ui::Node& ancestor, const ui::Node& node) {
    for (const ui::Node* current = &node; current != nullptr; current = current->parent()) {
        if (current == &ancestor) {
            return true;
        }
    }
    return false;
}

// Finds a newly exiting subtree that still holds focus and marks it handled; returns it when found.
ui::Node* take_exiting_with_focus(ui::Node& node, const ui::FocusManager& focus) {
    if (!node.presence_exiting()) {
        for (const auto& child : node.live_children()) {
            if (ui::Node* found = take_exiting_with_focus(*child, focus)) {
                return found;
            }
        }
        return nullptr;
    }
    if (node.presence_focus_handled()) {
        return nullptr;
    }
    node.set_presence_focus_handled(true);
    const ui::Node* const focused = focus.focused();
    if (focused == nullptr || !inside(node, *focused)) {
        return nullptr;
    }
    return &node;
}

} // namespace

void AppHost::Impl::configure_presence(ui::UpdateScheduler* installed) {
    if (installed == nullptr) {
        return;
    }
    installed->set_presence_limits(
        ui::PresenceLimits{config.presence_exit_timeout_ms, config.presence_max_exiting});
    installed->set_skip_animations(config.skip_animations);
    installed->set_presence_animating(&presence_animating_thunk, &animations);
    installed->set_diagnostic_sink(config.logger, &diagnostic_thunk);
}

void AppHost::Impl::settle_presence(HostFrame& frame) {
    // A state committed in the tick's scheduler flush awaits its first style pass; after that pass
    // we clear the await mark and complete no-animation transitions in the same frame. A state
    // that completes here needs one restyle/layout round to apply its detach or pseudo-state clear.
    for (int round = 0; round < 4; ++round) {
        if (!pipeline->resolve_presence()) {
            break;
        }
        suspend_layout_motion();
        layout_frame(frame, true);
    }
    // The presence rounds above were the frame's last layout work.
    observe_layout_motion();
}

void AppHost::Impl::observe_layout_motion() {
    ui::frame::LayoutMotion& motion = pipeline->layout_motion();
    motion.bind(sheet);
    motion.set_size_budget(config.layout_animation_max_nodes);
    motion.set_diagnostic_sink(config.logger, &diagnostic_thunk);
    if (restyle_count == motion_restyle_seen && !motion.snap_pending()) {
        return; // no layout round since the last pass: nothing can have moved
    }
    motion_restyle_seen = restyle_count;
    // Reduced motion and skipped animations (battery saver) apply the final layout at once; the
    // observer then only records origins.
    const bool animate = !reduced_motion && !config.skip_animations;
    // Low power keeps position slides and drops size tweens.
    (void)pipeline->observe_layout_motion(root, *provider, animate, !config.low_power);
}

void AppHost::Impl::layout_frame_with_motion(HostFrame& frame, bool geometry_work, double dt) {
    motion_round_ran = false;
    const bool snap_motion =
        pipeline->layout_motion().snap_pending() && pipeline->layout_motion().shaping();
    if (geometry_work || snap_motion) {
        suspend_layout_motion();
    }
    layout_frame(frame, geometry_work || snap_motion);
    focus_out_of_exiting();
    settle_presence(frame);
    motion_round_ran = layout_motion_round(frame, dt);
}

// Real layout work while a tween pins a size (or a CSS overlay shapes one) must see the natural
// layout: the observer compares natural sizes, and an interruption retargets from what is shown.
void AppHost::Impl::suspend_layout_motion() {
    ui::frame::LayoutMotion& motion = pipeline->layout_motion();
    if (motion_suspended || !motion.shaping()) {
        return;
    }
    motion_suspended = true;
    motion.set_suspended(true);
    pipeline->mark_layout_motion_nodes(root);
}

bool AppHost::Impl::layout_motion_round(HostFrame& frame, double dt) {
    ui::frame::LayoutMotion& motion = pipeline->layout_motion();
    const bool resumed = motion_suspended;
    motion_suspended = false;
    motion.set_suspended(false);
    const bool stepped = pipeline->advance_layout_motion(root, dt);
    if (!stepped && !resumed) {
        return false;
    }
    layout_frame(frame, true);
    // The round above was the tweened layout, not a natural one the observer should read.
    motion_restyle_seen = restyle_count;
    return true;
}

void AppHost::set_low_power(bool enabled) {
    Impl& state = *impl_;
    if (state.config.low_power == enabled) {
        return;
    }
    state.config.low_power = enabled;
    if (enabled && state.pipeline->layout_motion().drop_size()) {
        state.pipeline->mark_layout_motion_nodes(state.root);
        state.loop.mark_render_dirty();
    }
}

bool AppHost::low_power() const {
    return impl_->config.low_power;
}

void AppHost::snap_layout_motion() noexcept {
    impl_->pipeline->layout_motion().snap_next();
}

void AppHost::Impl::focus_out_of_exiting() {
    if (focus_manager == nullptr) {
        return;
    }
    ui::Node* const exiting = take_exiting_with_focus(root, *focus_manager);
    if (exiting == nullptr) {
        return;
    }
    // Move focus to the logical next target: the next focusable node after the exiting subtree in
    // tree order, or the previous one when the subtree is last. `focus_next` wraps
    // deterministically once the exiting subtree is excluded from the tab order.
    focus_manager->clear_focus();
    (void)focus_manager->focus_next(root);
}

} // namespace tessera::app

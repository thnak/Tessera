// SPDX-License-Identifier: MIT
//
// The repaint latches of AppHost: a full-target repaint, and the carried regions of a frame that
// was planned but never painted (ADR-083 follow-up 10). Both are applied after the pipeline's tick,
// which clears the damage accumulator, so they survive the tick they were requested before.

#include "host_impl.hpp"

namespace tessera::app {

void AppHost::request_full_repaint() {
    Impl& state = *impl_;
    state.full_repaint_pending = true;
    // The frame may be on-demand and the scene clean: the repaint request is its own wake source.
    state.loop.mark_render_dirty();
}

void AppHost::carry_unpainted(const rendering::RedrawPlan& plan) {
    Impl& state = *impl_;
    const std::size_t room = state.carried_damage.size() - state.carried_count;
    if (plan.full_redraw || plan.scissors.size() > room) {
        state.full_repaint_pending = true;
    } else {
        for (const rendering::rhi::Scissor& scissor : plan.scissors) {
            state.carried_damage[state.carried_count++] = scissor;
        }
    }
    state.loop.mark_render_dirty();
}

void AppHost::Impl::apply_repaint_latches() {
    if (full_repaint_pending) {
        damage->force_full_redraw();
    } else {
        // The plan's scissors are in the accumulator's own space (make_redraw_plan derived them
        // from it), so they go back unchanged; the redraw policy then judges them with the new
        // damage, exactly as if they had been damaged again this frame.
        for (std::size_t index = 0; index < carried_count; ++index) {
            const rendering::rhi::Scissor& scissor = carried_damage[index];
            damage->add({static_cast<float>(scissor.x), static_cast<float>(scissor.y),
                         static_cast<float>(scissor.width), static_cast<float>(scissor.height)});
        }
    }
    full_repaint_pending = false;
    carried_count = 0;
}

} // namespace tessera::app

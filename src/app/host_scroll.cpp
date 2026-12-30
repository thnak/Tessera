// SPDX-License-Identifier: MIT
//
// The scroll half of the host frame (docs/specs/interaction-defaults-v1.md sections 7.2 and 7.4):
// stepping smoothed scroll moves and the overlay scrollbar's show / hold / fade, and deciding what
// wakes the loop for them. A thumb in its hold needs one wake at the end of the hold, not a frame
// per tick, so an idle scroller parks; only the 150 ms fade ticks. Without a timer queue (a bare
// loop in a test) the host falls back to staying awake until the thumb is gone.

#include "host_impl.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node_scroll.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/scroll_motion.hpp"
#include "tessera/ui/scene/scroll_registry.hpp"
#include "tessera/ui/scene/scroll_zoom.hpp"
#include "tessera/ui/scene/scrollbar.hpp"

#include <algorithm>

namespace tessera::app {
namespace {

// The hold ends at a deadline, but the wake only has to be a few milliseconds late at worst; a
// small cushion keeps the fade from starting a frame before the timer fires on a coarse clock.
constexpr double kHoldWakeSlack = 0.002;
constexpr double kNominalFrame = 1.0 / 60.0;

} // namespace

void AppHost::Impl::reveal_focused_text_field() {
    if (!keyboard_reveal_pending_) {
        return;
    }
    ui::Node* const field = focus_manager != nullptr ? focus_manager->focused() : nullptr;
    if (field != nullptr && (field->element_kind() == ui::ElementKind::TextInput ||
                             field->element_kind() == ui::ElementKind::TextArea)) {
        (void)ui::scroll_into_view(*field);
    }
    if (!safe_area.animating()) {
        keyboard_reveal_pending_ = false;
    }
}

const ui::ScrollPhysicsProfile& AppHost::scroll_physics() const {
    return impl_->scroll_physics;
}

void AppHost::Impl::step_scroll(double dt) {
    const std::uint64_t epoch = ui::scroll_activity_epoch();
    if (!scroll_active && epoch == scroll_activity_seen) {
        return; // nothing is moving and nothing started since the last walk
    }
    if (scroll_hold_only && epoch == scroll_activity_seen &&
        loop.now_seconds() < scroll_hold_deadline) {
        // Still in the hold: three whole-tree walks would find the thumb exactly as it was.
        scroll_skipped_dt += dt;
        return;
    }
    // The first walk after a parked stretch must not spend the whole idle gap as one step: a move
    // that just started would finish in a single frame. It takes one nominal frame instead, which
    // also gives that frame something to paint. A walk that follows an active one (a move, a fade,
    // or the hold timer's wake) carries the real elapsed time.
    // The same holds for a move that starts while the loop is parked on a thumb's hold (the last
    // walk left the timer set and something has scrolled since): that idle time is not the move's.
    const bool woke_parked = hold_timer.has_value() && epoch != scroll_activity_seen;
    const double step =
        scroll_active && !woke_parked ? dt + scroll_skipped_dt : std::min(dt, kNominalFrame);
    scroll_skipped_dt = 0.0;
    scroll_hold_only = false;
    // Smooth moves, flings and the overscroll spring all keep the loop ticking while they run.
    // The scroll containers only: a pointer move that shows a thumb used to start three walks of
    // every node (a 3,000-row table is 48,000) on each frame of the fade.
    ui::scroll_registry::collect_under(root, scroll_nodes);
    const std::size_t moving =
        ui::advance_scroll_animations(scroll_nodes, step, reduced_motion) +
        ui::advance_scroll_motions(scroll_nodes, step, reduced_motion, &scroll_physics) +
        ui::advance_scroll_zoom_animations(scroll_nodes, step, reduced_motion);
    const ui::ScrollbarActivity bars =
        ui::advance_scrollbars_activity(scroll_nodes, step, reduced_motion);
    scroll_active = moving > 0 || bars.active() > 0;
    scroll_activity_seen = ui::scroll_activity_epoch();

    const double now = loop.now_seconds();
    runtime::TimerQueue* timers = loop.timer_queue();
    if (hold_timer.has_value() && timers != nullptr) {
        (void)timers->cancel(*hold_timer);
        hold_timer.reset();
    }
    if (moving > 0 || bars.fading > 0) {
        // A move or a fade ticks every frame. A frame request, not a render-dirty mark: the
        // drivers clear that latch after each frame they run.
        loop.request_frame();
        return;
    }
    if (bars.holding == 0) {
        // Nothing visible changes until the pointer moves, which wakes the loop by itself: a
        // pinned thumb parks the loop and a hidden one has nothing left to do.
        scroll_active = false;
        return;
    }
    if (timers == nullptr) {
        loop.request_frame();
        return;
    }
    runtime::RuntimeLoop* const owner = &loop;
    // Only a hold that ends by timer may skip the walk: it is the timer's wake that ends the skip.
    scroll_hold_only = moving == 0 && bars.fading == 0 && bars.pinned == 0;
    scroll_hold_deadline = now + static_cast<double>(bars.next_hold);
    hold_timer =
        timers->schedule_one_shot(now + static_cast<double>(bars.next_hold) + kHoldWakeSlack,
                                  [owner] { owner->request_frame(); });
    if (!hold_timer.has_value()) {
        scroll_hold_only = false;
        loop.request_frame(); // a full timer queue degrades to ticking, never to a stuck thumb
    }
}

} // namespace tessera::app

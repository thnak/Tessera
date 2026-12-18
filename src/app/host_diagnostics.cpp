// SPDX-License-Identifier: MIT
//
// The per-frame diagnostics record (Phase 1, docs/design/perf-diagnostics-wiring.md). Split out
// of host.cpp, which is at its size budget, in the same way as host_paint.cpp and
// host_accessors.cpp.

#include "host_impl.hpp"

namespace tessera::app {

void AppHost::Impl::record_frame_diagnostics() {
    // One sample per completed frame: the begin_frame halves, the paint half stamped by
    // paint()/paint_scene(), and the fields the render decision already carries. `frame_ms` here
    // is the in-host CPU cost through the paint; the window driver separately feeds its
    // through-present cost to the adaptive controller and the budget recorder, so the two are
    // deliberately close but not identical. Allocations stay 0 unless a counting-operator-new
    // binary installed the hook (set_allocation_counter).
    runtime::FrameDiagnosticsSample sample;
    sample.steps = 1;
    sample.damage_rects = last_render.damage.rects;
    sample.redraw_scissors = last_render.redraw_plan.scissors.size();
    sample.full_redraw = last_render.full_redraw;
    sample.style_ms = last_style_ms;
    sample.layout_ms = last_layout_ms;
    sample.paint_ms = last_paint_ms;
    sample.record_ms = last_record_ms;
    sample.submit_ms = last_submit_ms;
    sample.frame_ms =
        last_style_ms + last_layout_ms + last_paint_ms + last_record_ms + last_submit_ms;
    if (allocation_counter_ != nullptr) {
        const std::size_t allocations = allocation_counter_(allocation_counter_user_);
        sample.allocations =
            allocations >= allocations_reported_ ? allocations - allocations_reported_ : 0;
        allocations_reported_ = allocations;
    }
    frame_diagnostics.record(sample);
    last_paint_ms = 0.0;
    last_record_ms = 0.0;
    last_submit_ms = 0.0;
}

} // namespace tessera::app
